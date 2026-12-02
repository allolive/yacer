#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Apply every package's patch stack to its pinned source, and report.

prepare-tree.py does this for Kodi, because that is the tree the tests
compile. The other packages are never apply-tested at all: a patch that has
stopped applying to common_drivers is found hours into a kernel build, or not
until CI runs. This applies all of them the way scripts/unpack does - same
order, same zero fuzz for ours - and says which stacks are clean.

A stack does not stop at its first failure: every patch is tried, and each one
that does not apply is reported, classed as

  CONFLICT      it does not apply even at fuzz 3: the code it was written
                against has changed
  FUZZ-ONLY     it applies at fuzz 3 but not at the zero fuzz ours use: the
                context around a hunk moved, the change itself still fits
  UPSTREAM-HAS  it applies in reverse: upstream already carries the change

A failing patch is then applied as far as it goes, so the patches after it are
tried against as much of the stack as possible; a failure in a file an earlier
failure left half-patched is marked as possibly following from it.

With --since (the CoreELEC tree, or commit, the stacks were written against),
each failure names the upstream commits behind it: for a package whose source
is a GitHub commit archive, the commits between the two pinned versions that
touch the failing file, those whose removed lines meet a failing hunk first.
CoreELEC/xbmc is rebased, so the old pin is not an ancestor of the new one: a
commit of the new pin whose subject is on the old side is the same commit
rebased, named only when its change to the file differs from its old twin's.
Upstream's own patches for the package that changed between the pins are
listed too.

It compiles nothing. Sources already cached by a build are reused; anything
missing is fetched unless --offline. Histories for naming commits are fetched
(shallow, --history-days) into --git-cache, or read from a local clone given
with --git NAME=PATH, which is never written to.

Run against any branch: --yacer REF reads the patches from that branch (or
commit) of this repository instead of the checkout, --coreelec takes a CoreELEC
tree or a commit of the CoreELEC repository this one shares objects with.

  tests/check-patch-stack.py                                  # this checkout, ../CoreELEC
  tests/check-patch-stack.py --yacer main --coreelec <tip> --since pin
"""

import argparse
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

from native_source import CORELEC, REPO

PROJECT = "Amlogic-ce"
PATCH_ARCH = "aarch64"
GITHUB_ARCHIVE = re.compile(r"https://github\.com/([^/]+)/([^/]+)/archive/")
FULL_SHA = re.compile(r"[0-9a-f]{40}")
OK, CONFLICT, FUZZ, HAS = "ok", "CONFLICT", "FUZZ-ONLY", "UPSTREAM-HAS"


def packages(yacer=REPO):
    """Every package our branch patches, in the order the groups apply."""
    found = {}
    for path in sorted((yacer / "patches-yacer").glob("*/*/")):
        name = path.name
        if name.endswith("_tests") or not any(path.glob("*.patch")):
            continue
        found.setdefault(name, None)
    return sorted(found)


def package_dir(name, tree=CORELEC):
    """The project override wins over the generic package, as the build does."""
    for root in (tree / f"projects/{PROJECT}/packages", tree / "packages"):
        for candidate in root.rglob(f"{name}/package.mk"):
            return candidate.parent
    return None


def declared(mk, key):
    match = re.search(rf'^{key}="([^"]*)"', mk.read_text(), re.MULTILINE)
    return match[1] if match else ""


def archive_for(name, directory, pin, download, tree=CORELEC, caches=()):
    """The cached source archive for PIN: TREE's sources/ first, then CACHES;
    fetched into TREE's sources/ when missing and DOWNLOAD."""
    roots = [tree / "sources", *caches]
    for root in roots:
        cache = root / name
        hits = [path for path in sorted(cache.glob(f"*{pin}*"))
                if path.suffix not in (".sha256", ".url")] if cache.is_dir() else []
        if hits:
            return hits[0]
    url = declared(directory / "package.mk", "PKG_URL").replace("${PKG_VERSION}", pin)
    url = url.replace("$PKG_VERSION", pin).replace("${PKG_NAME}", name)
    if not url or not download:
        return None
    cache = roots[0] / name
    cache.mkdir(parents=True, exist_ok=True)
    target = cache / url.rsplit("/", 1)[-1].replace(pin, f"{name}-{pin}")
    handle, partial = tempfile.mkstemp(dir=cache, prefix=f".{name}-", suffix=".part")
    os.close(handle)
    Path(partial).unlink()
    try:
        subprocess.run(["curl", "-sSLf", "--retry", "3", "--connect-timeout", "20",
                        "--speed-limit", "1000", "--speed-time", "60", "--max-time", "900",
                        "-o", partial, url], check=True)
        Path(partial).rename(target)
    except BaseException:
        Path(partial).unlink(missing_ok=True)
        raise
    return target


def upstream_dirs(name, directory, pin, tree=CORELEC):
    """scripts/unpack's directories for upstream's patches, in order."""
    package = directory / "patches"
    project = tree / f"projects/{PROJECT}/patches/{name}"
    device = tree / f"projects/{PROJECT}/devices"
    found = [package, package / PATCH_ARCH, package / pin, package / pin / PATCH_ARCH,
             project, project / PATCH_ARCH, project / pin]
    return found + sorted(device.glob(f"*/patches/{name}"))


def ordered(name, directory, pin, tree=CORELEC, yacer=REPO):
    """scripts/unpack's patch order, for one package: upstream's, then ours."""
    result = [(path, False) for directory in upstream_dirs(name, directory, pin, tree)
              if directory.is_dir() for path in sorted(directory.glob("*.patch"))]
    ours = [(f"{path.parent.parent.name.split('-', 1)[0]}_{path.name}", path)
            for path in (yacer / "patches-yacer").glob(f"*/{name}/*.patch")]
    result.extend((path, True) for _, path in sorted(ours))
    return result


def unpack(archive, destination):
    if archive.name.endswith((".tar.gz", ".tgz", ".tar.xz", ".tar.bz2", ".tar.zst")):
        with tarfile.open(archive) as handle:
            members = []
            for member in handle:
                member.name = member.name.partition("/")[2]
                if member.name:
                    members.append(member)
            handle.extractall(destination, members=members, filter="data")
        return True
    return False


# ----------------------------------------------------------------- one patch

def hunks_by_file(text):
    """{path: [hunk lines, ...]} as patch numbers them: per file, from 1."""
    files, current, hunk, old = {}, None, None, None
    left = [0, 0]           # lines of the hunk still to come: old side, new side
    for line in text.splitlines():
        if hunk is not None and (left[0] > 0 or left[1] > 0):
            hunk.append(line)
            if line.startswith("\\"):
                continue
            if line[:1] in (" ", "-", ""):
                left[0] -= 1
            if line[:1] in (" ", "+", ""):
                left[1] -= 1
            continue
        hunk = None
        if line.startswith("--- "):
            old = line[4:].split("\t")[0].strip()
        elif line.startswith("+++ ") and old is not None:
            new = line[4:].split("\t")[0].strip()
            path = old if new == "/dev/null" else new
            current = files.setdefault(path.partition("/")[2], [])
            old = None
        elif line.startswith("@@") and current is not None:
            match = re.match(r"@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@", line)
            if match:
                left = [int(match[1] or 1), int(match[2] or 1)]
                hunk = []
                current.append(hunk)
    return files


def read_patch_output(output):
    """{file: {"failed": [hunk], "fuzz": [hunk]}} and the files patch could not find."""
    files, missing, current = {}, [], None
    for line in output.splitlines():
        match = re.match(r"(?:patching|checking) file (.+)$", line)
        if match:
            current = files.setdefault(match[1].strip().strip("'"), {"failed": [], "fuzz": []})
            continue
        match = re.match(r"Hunk #(\d+) FAILED", line)
        if match and current is not None:
            current["failed"].append(int(match[1]))
            continue
        match = re.match(r"Hunk #(\d+) succeeded at .* with fuzz", line)
        if match and current is not None:
            current["fuzz"].append(int(match[1]))
            continue
        if "Reversed (or previously applied) patch detected" in line and current is not None:
            current["reversed"] = True
            continue
        match = re.search(r"can't find file to patch|No file to patch", line)
        if match:
            missing.append(line.strip())
    return {name: info for name, info in files.items()
            if info["failed"] or info["fuzz"] or info.get("reversed")}, missing


@dataclass
class Result:
    patch: Path
    ours: bool
    status: str = OK
    files: dict = field(default_factory=dict)      # file -> {"failed": [...], "fuzz": [...]}
    missing: list = field(default_factory=list)
    detail: list = field(default_factory=list)
    follows: list = field(default_factory=list)    # files an earlier failure left half-patched
    upstream: dict = field(default_factory=dict)   # file -> [commit notes]

    def label(self, yacer):
        if self.ours:
            return str(self.patch.relative_to(yacer / "patches-yacer"))
        return "upstream " + self.patch.name


def run(command, text, cwd):
    result = subprocess.run(command, input=text, text=True, cwd=cwd, capture_output=True,
                            timeout=300)
    return result.returncode, result.stdout + result.stderr


def apply_patch(path, yacer, work):
    """Apply one patch as the build does. On failure: classify it, then apply
    what can be applied so the rest of the stack meets as much as possible."""
    text = path.read_text(errors="replace")
    result = Result(path, yacer)
    if re.search(r"^(GIT binary patch|rename from|rename to)", text, re.MULTILINE):
        base = ["git", "apply", "-p1", "--whitespace=nowarn"]
        code, output = run(base, text, work)
        if code == 0:
            return result
        reverse, _ = run(base + ["--check", "-R"], text, work)
        result.status = HAS if reverse == 0 else CONFLICT
        result.detail = output.strip().splitlines()[:8]
        for line in output.splitlines():
            match = re.match(r"error: patch failed: (.+):(\d+)$", line)
            if match:
                result.files.setdefault(match[1], {"failed": [], "fuzz": []})
        if result.status == CONFLICT:
            run(base + ["--reject"], text, work)
        return result

    base = ["patch", "-p1", "--batch", "--forward", "--no-backup-if-mismatch"]
    zero = ["--fuzz=0"] if yacer else []
    code, output = run(base + zero + ["--dry-run"], text, work)
    if code == 0:
        run(base + zero, text, work)
        return result
    result.files, result.missing = read_patch_output(output)
    result.detail = [line for line in output.splitlines()
                     if re.search(r"FAILED|can't find|Reversed|No file to patch|malformed", line)][:8]
    reverse, _ = run(["patch", "-p1", "--batch", "-R", "--dry-run", "--fuzz=0"], text, work)
    if reverse == 0:
        result.status = HAS
        return result
    code3, output3 = run(base + ["--fuzz=3", "--dry-run"], text, work)
    if code3 == 0:
        result.status = FUZZ
        fuzzy, _ = read_patch_output(output3)
        for name, info in fuzzy.items():
            result.files.setdefault(name, {"failed": [], "fuzz": []})["fuzz"] = info["fuzz"]
    else:
        result.status = CONFLICT
    run(base + ["--fuzz=3", "--force", "-r", "-"], text, work)
    return result


# ------------------------------------------------------ the commits behind it

def git(repo, *args, check=True):
    result = subprocess.run(["git", "-C", str(repo), *args], capture_output=True)
    if check and result.returncode:
        raise RuntimeError(f"git {' '.join(args[:3])}: "
                           f"{result.stderr.decode(errors='replace').strip()[:300]}")
    return result.stdout.decode(errors="replace")


def has_commit(repo, sha):
    return subprocess.run(["git", "-C", str(repo), "cat-file", "-e", f"{sha}^{{commit}}"],
                          capture_output=True).returncode == 0


class Histories:
    """Git histories of the packages built from GitHub commit archives."""

    def __init__(self, cache, local, days, offline):
        self.cache, self.local, self.days, self.offline = cache, local, days, offline
        self.notes = {}

    def repository(self, name, url, old, new):
        if name in self.local and has_commit(self.local[name], old) and \
                has_commit(self.local[name], new):
            return self.local[name]
        match = GITHUB_ARCHIVE.match(url)
        if not match or not FULL_SHA.fullmatch(old) or not FULL_SHA.fullmatch(new):
            self.notes[name] = "its source is not a GitHub commit archive"
            return None
        owner, project = match[1], match[2]
        repo = self.cache / f"{owner}_{project}.git"
        if not repo.is_dir():
            if self.offline:
                self.notes[name] = "no history cached (--offline)"
                return None
            repo.mkdir(parents=True)
            git(repo, "init", "-q", "--bare")
        missing = [sha for sha in (old, new) if not has_commit(repo, sha)]
        if missing and not self.offline:
            remote = f"https://github.com/{owner}/{project}.git"
            fetch = ["fetch", "-q", "--no-tags", f"--shallow-since={self.days} days ago", remote]
            if subprocess.run(["git", "-C", str(repo), *fetch, *missing],
                              capture_output=True).returncode:
                for sha in missing:   # one older than the window, or gone upstream
                    subprocess.run(["git", "-C", str(repo), *fetch, sha], capture_output=True)
                    if not has_commit(repo, sha):
                        subprocess.run(["git", "-C", str(repo), "fetch", "-q", "--no-tags",
                                        "--depth=1", remote, sha], capture_output=True)
        if not has_commit(repo, new):
            self.notes[name] = f"{new[:10]} could not be fetched"
            return None
        if not has_commit(repo, old):
            self.notes[name] = f"the old pin {old[:10]} could not be fetched (gone in a rebase?)"
            return None
        return repo


def removed_lines(lines):
    return {line[1:].strip() for line in lines
            if line[:1] in ("-", " ") and len(line[1:].strip()) >= 8}


def changed_lines(diff):
    return [line[1:].strip() for line in diff.splitlines()
            if line[:1] in ("-", "+") and not line.startswith(("---", "+++"))]


def commits_behind(repo, old, new, path, hunks):
    """The upstream commits between OLD and NEW that changed PATH, as notes,
    those whose removed lines meet one of HUNKS (our failing hunks' lines) first."""
    shallow = set()
    shallow_file = Path(git(repo, "rev-parse", "--git-dir").strip())
    if not shallow_file.is_absolute():
        shallow_file = repo / shallow_file
    if (shallow_file / "shallow").exists():
        shallow = set((shallow_file / "shallow").read_text().split())
    twins = {}
    for line in git(repo, "log", "--format=%H%x00%s", old, "--", path).splitlines():
        sha, _, subject = line.partition("\x00")
        twins.setdefault(subject, sha)
    hits, others = [], []
    for line in git(repo, "log", "--format=%H%x00%s", f"{old}..{new}", "--", path).splitlines():
        sha, _, subject = line.partition("\x00")
        if sha in shallow:
            continue
        diff = git(repo, "diff", "-U0", f"{sha}^", sha, "--", path, check=False)
        kind = "new"
        twin = twins.get(subject)
        if twin:
            if twin in shallow:
                continue
            before = git(repo, "diff", "-U0", f"{twin}^", twin, "--", path, check=False)
            if changed_lines(before) == changed_lines(diff):
                continue        # the same change, rebased
            kind = f"rebased, changed (was {twin[:10]})"
        touched = {line[1:].strip() for line in diff.splitlines()
                   if line.startswith("-") and not line.startswith("---")}
        met = [number for number, lines in hunks.items() if touched & lines]
        note = f"{sha[:10]} {subject}" + (f"  [{kind}]" if kind != "new" else "")
        if met:
            hits.append(note + "  (hunk " + ", ".join(map(str, met)) + ")")
        else:
            others.append(note)
    return hits, others


def changed_upstream_patches(name, old_tree, old_pin, new_tree, new_pin):
    """Upstream's own patches for NAME that differ between the two trees."""
    def collect(tree, pin):
        directory = package_dir(name, tree)
        if directory is None:
            return {}
        found = {}
        for root in upstream_dirs(name, directory, pin, tree):
            if root.is_dir():
                for path in sorted(root.glob("*.patch")):
                    found[str(path.relative_to(tree))] = path.read_bytes()
        return found
    before, after = collect(old_tree, old_pin), collect(new_tree, new_pin)
    changes = [f"+ {p}" for p in after if p not in before]
    changes += [f"~ {p}" for p in after if p in before and before[p] != after[p]]
    changes += [f"- {p}" for p in before if p not in after]
    return changes


# --------------------------------------------------------------- one package

@dataclass
class Stack:
    name: str
    pin: str = ""
    old_pin: str = ""
    problem: str = ""
    applied: int = 0
    results: list = field(default_factory=list)
    upstream_patches: list = field(default_factory=list)
    history_note: str = ""

    @property
    def failures(self):
        return [r for r in self.results if r.status != OK]


def check(name, tree, yacer, args, histories, since=None):
    stack = Stack(name)
    directory = package_dir(name, tree)
    if directory is None:
        stack.problem = "no package.mk in the tree"
        return stack
    stack.pin = declared(directory / "package.mk", "PKG_VERSION")
    archive = archive_for(name, directory, stack.pin, not args.offline, tree, args.sources)
    if archive is None:
        stack.problem = f"no cached source for pin {stack.pin or '?'}"
        return stack
    work = Path(tempfile.mkdtemp(prefix=f"yacer-{name}-"))
    try:
        if not unpack(archive, work):
            stack.problem = f"cannot unpack {archive.name}"
            return stack
        half_patched = set()
        for path, ours in ordered(name, directory, stack.pin, tree, yacer):
            result = apply_patch(path, ours, work)
            stack.results.append(result)
            if result.status == OK:
                stack.applied += 1
                continue
            failed_here = set(result.files)
            result.follows = sorted(failed_here & half_patched)
            if result.status != HAS:
                half_patched |= failed_here
        if since is not None and stack.failures:
            name_upstream(stack, directory, tree, since, histories)
        return stack
    finally:
        if args.keep:
            print(f"  kept {work}")
        else:
            shutil.rmtree(work, ignore_errors=True)


def name_upstream(stack, directory, tree, since, histories):
    old_dir = package_dir(stack.name, since)
    if old_dir is None:
        stack.history_note = "not in the --since tree"
        return
    stack.old_pin = declared(old_dir / "package.mk", "PKG_VERSION")
    stack.upstream_patches = changed_upstream_patches(stack.name, since, stack.old_pin,
                                                      tree, stack.pin)
    if stack.old_pin == stack.pin:
        stack.history_note = "same source pin on both sides"
        return
    url = declared(directory / "package.mk", "PKG_URL")
    repo = histories.repository(stack.name, url, stack.old_pin, stack.pin)
    if repo is None:
        stack.history_note = histories.notes.get(stack.name, "")
        return
    for result in stack.failures:
        if result.status == HAS:
            continue
        blocks = hunks_by_file(result.patch.read_text(errors="replace"))
        names = list(result.files) or list(blocks)
        for path in names:
            numbers = result.files.get(path, {}).get("failed") or \
                result.files.get(path, {}).get("fuzz") or []
            lines = {n: removed_lines(blocks.get(path, [[]] * n)[n - 1])
                     for n in numbers if n <= len(blocks.get(path, []))}
            hits, others = commits_behind(repo, stack.old_pin, stack.pin, path, lines)
            notes = hits + others[:max(0, 5 - len(hits))]
            if len(others) > len(notes) - len(hits):
                notes.append(f"... {len(others) - (len(notes) - len(hits))} more touching it")
            result.upstream[path] = notes or ["no upstream commit touches it between the pins"]


# ------------------------------------------------------------------- report

def describe(stack, yacer):
    lines = []
    head = f"## {stack.name} {stack.pin[:10]}"
    if stack.old_pin and stack.old_pin != stack.pin:
        head += f" (was {stack.old_pin[:10]})"
    lines.append(head)
    if stack.problem:
        lines.append(f"  FAILED    {stack.problem}")
        return lines
    lines.append(f"  applied   {stack.applied} of {len(stack.results)}")
    for result in stack.failures:
        lines.append(f"  {result.status:<12}{result.label(yacer)}")
        for path, info in result.files.items():
            parts = []
            if info["failed"]:
                parts.append("hunk " + ", ".join(map(str, info["failed"])) + " failed")
            if info["fuzz"]:
                parts.append("fuzz at hunk " + ", ".join(map(str, info["fuzz"])))
            if info.get("reversed"):
                parts.append("reads as already applied, skipped whole")
            lines.append(f"      {path}: {'; '.join(parts) or 'does not apply'}")
            for note in result.upstream.get(path, []):
                lines.append(f"          {note}")
        for line in result.missing:
            lines.append(f"      {line}")
        if not result.files and not result.missing:
            lines.extend(f"      {line}" for line in result.detail)
        if result.follows:
            lines.append("      after an earlier failure in " + ", ".join(result.follows)
                         + ": may follow from it")
    if stack.failures and stack.history_note:
        lines.append(f"  (no upstream commits named: {stack.history_note})")
    if stack.failures and stack.upstream_patches:
        lines.append("  upstream's own patches changed between the pins:")
        lines.extend(f"      {change}" for change in stack.upstream_patches)
    return lines


def summary_markdown(stacks, yacer, title):
    rows = [f"### {title}", "", "| package | applied | conflict | fuzz only | upstream has |",
            "|---|---|---|---|---|"]
    for stack in stacks:
        if stack.problem:
            rows.append(f"| {stack.name} | {stack.problem} | | | |")
            continue
        count = {kind: sum(r.status == kind for r in stack.results) for kind in (CONFLICT, FUZZ, HAS)}
        rows.append(f"| {stack.name} | {stack.applied}/{len(stack.results)} | {count[CONFLICT]} "
                    f"| {count[FUZZ]} | {count[HAS]} |")
    details = [line for stack in stacks if stack.problem or stack.failures
               for line in describe(stack, yacer)]
    if details:
        rows += ["", "```", *details, "```"]
    return "\n".join(rows) + "\n"


def as_json(stacks, yacer):
    return [{"package": s.name, "pin": s.pin, "old_pin": s.old_pin, "problem": s.problem,
             "applied": s.applied, "total": len(s.results), "history": s.history_note,
             "upstream_patches": s.upstream_patches,
             "failures": [{"patch": r.label(yacer), "status": r.status, "files": r.files,
                           "missing": r.missing, "follows": r.follows, "upstream": r.upstream,
                           "detail": r.detail} for r in s.failures]} for s in stacks]


# --------------------------------------------------------------------- trees

def from_ref(ref, destination, paths=()):
    """A commit of this repository (which shares objects with the CoreELEC
    mirror) unpacked into DESTINATION."""
    sha = git(REPO, "rev-parse", "--verify", f"{ref}^{{commit}}").strip()
    destination.mkdir(parents=True)
    archive = subprocess.run(["git", "-C", str(REPO), "archive", "--format=tar", sha, *paths],
                             capture_output=True, check=True).stdout
    subprocess.run(["tar", "-x", "-C", str(destination)], input=archive, check=True)
    return destination, sha


def tree_arg(spec, scratch, label, paths=()):
    path = Path(spec).expanduser()
    if path.is_dir():
        return path.resolve(), None
    return from_ref(spec, scratch / label, paths)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--offline", action="store_true", help="never fetch a missing source")
    parser.add_argument("--keep", action="store_true", help="leave the unpacked trees behind")
    parser.add_argument("--yacer", default=str(REPO),
                        help="our patches: a yacer checkout, or a branch/commit of this "
                             "repository (default: this checkout)")
    parser.add_argument("--coreelec", default=str(CORELEC),
                        help="the CoreELEC tree to apply to, or a commit of the CoreELEC "
                             "repository (default: %(default)s)")
    parser.add_argument("--since", default=None,
                        help="the CoreELEC tree or commit the stacks were written against, "
                             "to name the upstream commits behind each failure; 'pin' is "
                             "the coreelec.pin of the --yacer branch")
    parser.add_argument("--sources", action="append", type=Path, default=[],
                        help="another directory of cached sources (as CoreELEC's sources/)")
    parser.add_argument("--git", action="append", default=[], metavar="NAME=PATH",
                        help="a local clone holding package NAME's history (read only)")
    parser.add_argument("--git-cache", type=Path,
                        default=Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache"))
                        / "yacer-patch-stack",
                        help="where fetched histories are kept (default: %(default)s)")
    parser.add_argument("--history-days", type=int, default=240,
                        help="how far back a fetched history reaches (default: %(default)s)")
    parser.add_argument("--json", type=Path, help="also write the findings here as JSON")
    parser.add_argument("--report-only", action="store_true",
                        help="exit 0 whatever fails (the report says what did)")
    parser.add_argument("packages", nargs="*", help="only these packages")
    args = parser.parse_args()
    sys.dont_write_bytecode = True

    scratch = Path(tempfile.mkdtemp(prefix="yacer-stack-check-"))
    try:
        yacer, yacer_sha = tree_arg(args.yacer, scratch, "yacer",
                                    ("patches-yacer", "coreelec.pin"))
        tree, tree_sha = tree_arg(args.coreelec, scratch, "coreelec")
        since = None
        if args.since:
            spec = args.since
            if spec == "pin":
                spec = (yacer / "coreelec.pin").read_text().strip()
            since, _ = tree_arg(spec, scratch, "since")
        args.sources += [CORELEC / "sources"]
        local = dict(item.split("=", 1) for item in args.git)
        histories = Histories(args.git_cache, {k: Path(v).expanduser() for k, v in local.items()},
                              args.history_days, args.offline)

        title = f"patches of {args.yacer}" + (f" ({yacer_sha[:10]})" if yacer_sha else "")
        title += f" on CoreELEC {tree_sha[:10] if tree_sha else tree}"
        print(f"# {title}")
        wanted = args.packages or packages(yacer)
        stacks = []
        for name in wanted:
            stack = check(name, tree, yacer, args, histories, since)
            stacks.append(stack)
            for line in describe(stack, yacer):
                print(line)
            sys.stdout.flush()

        bad = [s for s in stacks if s.problem or s.failures]
        print("\n#### SUMMARY")
        for stack in stacks:
            if stack.problem:
                print(f"  FAILED  {stack.name:<20} {stack.problem}")
            elif stack.failures:
                kinds = {}
                for result in stack.failures:
                    kinds[result.status] = kinds.get(result.status, 0) + 1
                print(f"  FAILED  {stack.name:<20} " +
                      ", ".join(f"{n} {k}" for k, n in sorted(kinds.items())))
            else:
                print(f"  ok      {stack.name:<20} {stack.applied} patches")
        print(f"{len(stacks) - len(bad)}/{len(stacks)} package stacks apply")
        if args.json:
            args.json.write_text(json.dumps(as_json(stacks, yacer), indent=1) + "\n")
        if os.environ.get("GITHUB_STEP_SUMMARY"):
            with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as handle:
                handle.write(summary_markdown(stacks, yacer, title))
        return 0 if args.report_only or not bad else 1
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
