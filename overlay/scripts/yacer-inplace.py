#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The two questions config/yacer-inplace cannot answer in shell.
#
#   yacer-inplace.py deps <plan.json> <stamps dir> <pkg:target>
#       Print the build stamp of every package <pkg:target> depends on, through
#       any depth, one per line. The build plan of the running multithreaded
#       build says what depends on what; the stamps say which content each of
#       those packages was last built from. Kodi's build directory is only
#       reused when none of them has changed since it was configured.
#
#   yacer-inplace.py check <build dir> <source dir> <changed list>
#       Say whether the build graph in <build dir> will notice every source
#       change in <changed list>. A changed file is safe when the last build
#       read it through something that is redone or rechecked every time:
#       an input or a recorded header dependency of a ninja edge (ninja sees
#       its new mtime), a file Kodi's export-files step copies into the build
#       tree (that step runs on every build), or a file installed straight
#       from the source tree (install always starts from an empty directory).
#       Anything else - a file nothing declared, a new file, a mode or symlink
#       change - is not provably picked up, and the build directory goes.
#       GNU patch's own leftovers (<file>.orig, <file>.rej, written when a
#       hunk lands with an offset or fails) are not sources and are passed:
#       they change whenever the patches before them do, and the build never
#       reads them (the install step even deletes them).
#       Exit 0 when it is safe; otherwise print the first reason and exit 1.

import json
import os
import re
import subprocess
import sys


def deps(plan_path, stamps, start):
    with open(plan_path) as f:
        plan = json.load(f)
    wants = {}
    for job in plan:
        wants.setdefault(job["name"], set()).update(job.get("wants", []))
    if start not in wants:
        print(f"{start} is not in the build plan", file=sys.stderr)
        return 1
    seen, todo = set(), list(wants[start])
    while todo:
        name = todo.pop()
        if name in seen:
            continue
        seen.add(name)
        todo.extend(wants.get(name, ()))
    for name in sorted(seen):
        pkg, _, target = name.partition(":")
        stamp = os.path.join(stamps, pkg, f"build_{target or 'target'}")
        value = "absent"
        try:
            with open(stamp) as f:
                m = re.search(r'^STAMP_PKG_DEEPHASH="([^"]*)"', f.read(), re.M)
                if m:
                    value = m.group(1)
        except OSError:
            pass
        print(f"dep {name} {value}")
    return 0


def ninja_tokens(line):
    """Split a ninja build line at unescaped spaces, undoing $-escapes."""
    out, cur, i = [], [], 0
    while i < len(line):
        c = line[i]
        if c == "$" and i + 1 < len(line):
            cur.append(line[i + 1])  # "$ ", "$:", "$$"
            i += 2
            continue
        if c == " ":
            if cur:
                out.append("".join(cur))
                cur = []
        else:
            cur.append(c)
        i += 1
    if cur:
        out.append("".join(cur))
    return out


def ninja_inputs(build_ninja, bdir):
    """Every explicit, implicit and order-only input of every edge."""
    found = set()
    with open(build_ninja) as f:
        text = f.read()
    text = text.replace("$\n", "")  # line continuations
    for line in text.split("\n"):
        if not line.startswith("build "):
            continue
        # outputs end at the first unescaped ':'
        m = re.match(r"build ((?:[^:$]|\$.)*):(.*)$", line)
        if not m:
            continue
        toks = ninja_tokens(m.group(2))
        for t in toks[1:]:  # toks[0] is the rule
            if t in ("|", "||", "|@"):
                continue
            found.add(os.path.normpath(os.path.join(bdir, t)))
    return found


def ninja_deps(bdir):
    """Every header (and other file) the compiler reported reading."""
    ninja = os.environ.get("YACER_NINJA", "ninja")
    res = subprocess.run([ninja, "-C", bdir, "-t", "deps"], capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError("ninja -t deps failed: " + res.stderr.strip())
    found = set()
    for line in res.stdout.splitlines():
        if line.startswith("    "):
            found.add(os.path.normpath(os.path.join(bdir, line.strip())))
    return found


def cmake_mentions(bdir, sdir, name, pattern):
    found = set()
    rx = re.compile(pattern)
    for root, dirs, files in os.walk(bdir):
        if name in files:
            with open(os.path.join(root, name), errors="replace") as f:
                for m in rx.finditer(f.read()):
                    p = os.path.normpath(m.group(1))
                    if p.startswith(sdir + os.sep):
                        found.add(p)
    return found


def check(bdir, sdir, listfile):
    bdir, sdir = os.path.abspath(bdir), os.path.abspath(sdir)
    changes = []
    with open(listfile) as f:
        for line in f:
            line = line.rstrip("\n")
            if line:
                kind, _, rel = line.partition(" ")
                changes.append((kind, rel))
    leftovers = [c for c in changes if c[1].endswith((".orig", ".rej"))]
    changes = [c for c in changes if not c[1].endswith((".orig", ".rej"))]
    if not changes:
        print(f"nothing changed but {len(leftovers)} patch leftover(s)")
        return 0

    for kind, rel in changes:
        if kind == "A":
            print(f"{rel} is new")
            return 1
        if kind in ("P", "S"):
            print(f"{rel} changed {'mode' if kind == 'P' else 'as a symlink'}")
            return 1

    if not os.path.isfile(os.path.join(bdir, "build.ninja")):
        print("there is no previous build graph")
        return 1
    # each set is read only when a path is not already in the ones before
    sets = {}
    readers = {
        "inputs": lambda: ninja_inputs(os.path.join(bdir, "build.ninja"), bdir),
        "deps": lambda: ninja_deps(bdir),
        # file(COPY "<src>" DESTINATION ...) and copy_if_different "<src>" in
        # the export-files script, which the always-run export-files target runs
        "exported": lambda: cmake_mentions(bdir, sdir, "ExportFiles.cmake",
                                           r'(?:file\(COPY|copy_if_different) "([^"]+)"'),
        # any source path a cmake_install.cmake names is installed from there
        "installed": lambda: cmake_mentions(bdir, sdir, "cmake_install.cmake", r'"(/[^"]+)"'),
    }

    def known(path, names):
        for name in names:
            if name not in sets:
                sets[name] = readers[name]()
            if path in sets[name]:
                return True
        return False

    counts = {"M": 0, "D": 0}
    for kind, rel in changes:
        path = os.path.normpath(os.path.join(sdir, rel))
        if kind == "M":
            ok = known(path, ("inputs", "deps", "exported", "installed"))
        elif kind == "D":
            # a deleted export would leave its old copy in the build tree
            ok = known(path, ("inputs", "deps", "installed")) and not known(path, ("exported",))
        else:
            print(f"unknown change '{kind} {rel}'")
            return 1
        if not ok:
            what = "changed" if kind == "M" else "deleted"
            print(f"{rel} {what}, and nothing in the build graph tracks it")
            return 1
        counts[kind] += 1
    print(f"{counts['M']} changed and {counts['D']} deleted file(s), all tracked"
          f" ({len(leftovers)} patch leftover(s) passed)")
    return 0


def main(argv):
    if len(argv) == 5 and argv[1] == "deps":
        return deps(argv[2], argv[3], argv[4])
    if len(argv) == 5 and argv[1] == "check":
        try:
            return check(argv[2], argv[3], argv[4])
        except (OSError, RuntimeError) as e:
            print(f"cannot read the build graph: {e}")
            return 1
    print("usage: yacer-inplace.py deps <plan> <stamps> <pkg:target> | check <build> <source> <list>", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
