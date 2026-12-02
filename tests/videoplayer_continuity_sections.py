# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile VideoPlayer's own timestamp continuity in a packet harness.

Extracts, unchanged, the StreamType enum (DVDDemux.h), CCurrentStream::dts_end
(VideoPlayer.h) and CVideoPlayer's UpdateCorrection, UpdateTimestamps,
UpdateLimits and CheckContinuity (VideoPlayer.cpp) at configure time, for a
harness that feeds them demuxed packets; the player class is the harness's.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer'
player = (root / 'VideoPlayer.cpp').read_text()
header = (root / 'VideoPlayer.h').read_text()
demux = (root / 'DVDDemuxers/DVDDemux.h').read_text()

def body(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

pieces = {
    'enum': body(demux, 'enum class StreamType') + ';',
    'dts_end': body(header, 'double dts_end()'),
    'methods': '\n\n'.join(
        body(player, signature).replace('CVideoPlayer::', 'Player::')
        for signature in ('void CVideoPlayer::UpdateCorrection(',
                          'void CVideoPlayer::UpdateTimestamps(',
                          'static void UpdateLimits(',
                          'bool CVideoPlayer::CheckContinuity(')),
}
out = Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
for name, text in pieces.items():
    (out / f'Continuity_{name}.inc').write_text(text + '\n')
