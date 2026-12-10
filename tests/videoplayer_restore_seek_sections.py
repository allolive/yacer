# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile VideoPlayer's own restore seek in a message harness.

Extracts, unchanged, CVideoPlayer::ProcessRestoreSeek (VideoPlayer.cpp, 29_31)
at configure time, for a harness that drives it through what can become of the
seek it queues - made, replaced, given up, made with nothing to flush - against
a stand-in message queue and process info; the player class is the harness's.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer'
player = (root / 'VideoPlayer.cpp').read_text()


def body(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


pieces = {
    'process': body(player, 'void CVideoPlayer::ProcessRestoreSeek(').replace('CVideoPlayer::', 'Player::'),
}
out = Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
for name, text in pieces.items():
    (out / f'RestoreSeek_{name}.inc').write_text(text + '\n')
