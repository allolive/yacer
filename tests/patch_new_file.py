#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""patch_new_file.py <patch-dir> <path> <out>: the file a patch in
<patch-dir> creates at <path>, as the patch creates it.

The kernel's pure frame-sequential 3D arithmetic is a header our
common_drivers patches add; the host tests compile that header exactly as it
ships, with no kernel tree. The patches are split into files the way the
Kodi staging splits them (native_source.file_blocks)."""
import sys
from pathlib import Path

from native_source import file_blocks

directory, wanted, out = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
found = []
for patch in sorted(directory.glob("*.patch")):
    for old, new, block in file_blocks(patch.read_text()):
        if old is not None or new != wanted:
            continue
        body = block.split("\n@@", 1)[1].split("\n", 1)[1] if "\n@@" in block else ""
        found.append([line[1:] for line in body.splitlines() if line.startswith("+")])
if len(found) != 1:
    sys.exit(f"{wanted} is created by {len(found)} patches in {directory}, not one")
out.parent.mkdir(parents=True, exist_ok=True)
text = "\n".join(found[0]) + "\n"
if not out.exists() or out.read_text() != text:
    out.write_text(text)
