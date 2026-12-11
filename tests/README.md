# Tests

Suites compile against a Kodi tree with every patch already applied, so
applying the stack is itself the first test: a patch that no longer applies, or
one of ours that only applies with fuzz, stops the run there.

    python3 tests/prepare-tree.py --out /tmp/kodi
    cmake -S tests -B /tmp/build -DKODI_SOURCE=/tmp/kodi
    cmake --build /tmp/build -j"$(nproc)"
    ctest --test-dir /tmp/build --output-on-failure

`-DYACER_SANITIZE=ON` adds the address and undefined-behaviour sanitizers.
`-DYACER_COVERAGE=ON`, with `tests/coverage.py`, reports gcov's figures for the
production code under test. GitHub Actions runs the same commands and publishes
the results.

## Where a suite lives

- `patches-yacer/<group>/<package>_tests/` - behaviour one of our patches adds.
- `tests/guards/<package>/` - behaviour required of the tree whoever provides
  it. When one of our patches is merged upstream its suite moves here: the
  patch goes, the guarantee does not, and a suite deleted with its patch cannot
  catch the change that later regresses it.

## libCEC

`prepare-tree.py` also unpacks the pinned libCEC and applies its stack the way
the build does - upstream's patches, then ours at zero fuzz - into
`<tree>/.yacer-libcec`. A suite compiles its translation units with
`LIBCEC_SOURCES`; the two headers libCEC's cmake would generate are generated
by `tests/CMakeLists.txt`, with no hardware backend. The suite supplies the
adapter itself, as `34-coreelec-cec_audio_system/libcec_tests/FakeAdapter.h`
does: a CEC bus with a TV on it, in place of the hardware.

## Dependencies a suite may need

FFmpeg's and fmt's headers, and libavutil's `crc.c`, are staged from the
tarballs the build already pins and verified against the checksum each
declares. `tests/shims/` stands in for dependencies that are built rather than
carried in the source - the logger, and libdovi's declarations. A shim replaces
infrastructure, never the code under test.

Collaborators that are ordinary functions are defined by the test binary
itself. That needs no mocking framework and no production change.

## Every package, not just Kodi

`tests/check-patch-stack.py` applies each package's patch stack to its pinned
source - kodi, common_drivers, media_modules-aml, gpu-aml, bluez and
CoreELEC-settings - and reports which apply. A stack does not stop at its
first failure: every patch that does not apply is listed, as a CONFLICT (not
even at fuzz 3), FUZZ-ONLY (fits at fuzz 3, not at our zero) or UPSTREAM-HAS
(applies in reverse). `--yacer <branch>` checks another branch's patches,
`--coreelec <tree or commit>` another CoreELEC, and `--since <tree, commit or
pin>` names the upstream commits behind each failure: those between the two
source pins that touch the failing file, the ones whose removed lines meet a
failing hunk first. CoreELEC/xbmc is rebased, so commits are paired by
subject, and a rebased one is named only when its change differs from its old
twin's. The daily upstream sync runs it for every branch in
`YACER_CHECK_BRANCHES` (or `main`) against the upstream tip:

    python3 tests/check-patch-stack.py --yacer integ/b21 \
        --coreelec <tip sha> --since pin --git kodi=../xbmc

`scripts/yacer-reanchor.py` carries the stacks to a newer upstream when they
stop applying: per package, a git repository with one commit per patch, rebased
onto the new source with git's 3-way merge. Most patches land on their own; the
rest stop as ordinary merge conflicts to resolve in that repository. `export`
then writes the patches back - unchanged ones as they were, changed ones with
their own header and a regenerated diff - and proves that the files, applied at
zero fuzz to a fresh tree, give exactly the rebased one.

## Proving a change on a real library

`subtitle-repair/` holds the Python reference the subtitle repairs of group 07
are built from - `reference.py` for the repairs, `ocr_engine.py` for undoing a
file's OCR misreadings - and `make_pack.py`, which builds a language pack from
a Hunspell dictionary. `check_library.py` runs the reference over a list of
real subtitle files and proves every edit is one a rule allows; with `--kodi`
(and `--native`, a prefix with Hunspell and CLD2 built for the host) it also
checks the C++ gives the same bytes and the same report, and with `--streams`
the same cue by cue, as a track inside the video, with the track's language
and without. The library is not in the repository, so it runs by hand, not
under ctest. `PLAN.md` is the plan.

The group's gtest suite links Hunspell: install `libhunspell-dev`, or point
`PKG_CONFIG_PATH` at a build of it.
