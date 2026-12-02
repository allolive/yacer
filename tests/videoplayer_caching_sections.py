# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile VideoPlayer's own caching state change in a clock harness.

Extracts, unchanged, CVideoPlayer's ECacheState (VideoPlayer.h) and
SetCaching (VideoPlayer.cpp) at configure time, for a harness that drives
them through a buffering hold against a stand-in clock and platform; the
player class is the harness's.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer'
player = (root / 'VideoPlayer.cpp').read_text()
header = (root / 'VideoPlayer.h').read_text()


def body(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


pieces = {
    'enum': body(header, 'enum ECacheState') + ';',
    'set_caching': body(player, 'void CVideoPlayer::SetCaching(').replace('CVideoPlayer::', 'Player::'),
}
out = Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
for name, text in pieces.items():
    (out / f'Caching_{name}.inc').write_text(text + '\n')
