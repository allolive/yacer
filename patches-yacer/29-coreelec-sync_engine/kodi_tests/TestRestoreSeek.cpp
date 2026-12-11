/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A Virtual Sound toggle while a film is paused reopens the engine's device, and the caps watcher
// has the player put its paused stream back on the film's time before it says "reopened" (29_31).
// CVideoPlayer::ProcessRestoreSeek, extracted unchanged from the patched tree
// (videoplayer_restore_seek_sections.py), runs once per pass of the player's loop, ahead of the
// messages; here against a stand-in message queue and process info, through everything that can
// become of the seek it queues. The ask is said made once no seek is queued and the streams are on
// the clock again, or at once when nothing was flushed: no fate of the seek leaves it unsaid while
// the film stays paused, and nothing outside the player ends the wait. A lost display, during which
// no sync can come, ends it at once.

#include "cores/VideoPlayer/Interface/TimingConstants.h"

#include <algorithm>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include <memory>
#include <utility>

#include <gtest/gtest.h>

namespace
{

struct IDVDStreamPlayer
{
  enum ESyncState
  {
    SYNC_STARTING,
    SYNC_WAITSYNC,
    SYNC_INSYNC,
  };
};

struct CDVDMsg
{
  enum Message
  {
    PLAYER_SEEK,
    PLAYER_SEEK_CHAPTER,
  };
  explicit CDVDMsg(Message type) : type(type) {}
  virtual ~CDVDMsg() = default;
  Message type;
};

struct CDVDMsgPlayerSeek : CDVDMsg
{
  struct CMode
  {
    double time = 0;
    bool relative = false;
    bool backward = false;
    bool accurate = true;
    bool sync = true;
    bool restore = true;
    bool trickplay = false;
  };
  explicit CDVDMsgPlayerSeek(CMode mode) : CDVDMsg(PLAYER_SEEK), mode(mode) {}
  CMode mode;
};

// The player's message queue, as far as the restore seek uses it.
struct Messenger
{
  void Put(std::shared_ptr<CDVDMsg> msg) { queue.push_back(std::move(msg)); }
  int GetPacketCount(CDVDMsg::Message type) const
  {
    return static_cast<int>(std::count_if(queue.begin(), queue.end(),
                                          [type](const auto& msg) { return msg->type == type; }));
  }
  std::shared_ptr<CDVDMsg> Take()
  {
    auto msg = queue.front();
    queue.pop_front();
    return msg;
  }
  std::deque<std::shared_ptr<CDVDMsg>> queue;
};

// CProcessInfo's restore seek accessors: numbered asks, the made mark only ever moves forward.
struct ProcessInfo
{
  unsigned int AskRestoreSeek() { return ++asked; }
  unsigned int RestoreSeekAsked() const { return asked; }
  void SetRestoreSeekMade(unsigned int ask) { made = std::max(made, ask); }
  unsigned int asked = 0;
  unsigned int made = 0;
};

struct InputStream
{
  bool IsRealtime() const { return realtime; }
  bool realtime = false;
};

struct State
{
  bool canseek = true;
};

struct CurrentStream
{
  int id = 0;
  IDVDStreamPlayer::ESyncState syncState = IDVDStreamPlayer::SYNC_INSYNC;
};

// The player, as far as ProcessRestoreSeek uses it.
class Player
{
public:
  void ProcessRestoreSeek();

  double GetUpdatedTime() const { return 1234567.0; }

  // A flush with sync while paused, as CVideoPlayer::FlushBuffers leaves it: both streams out of
  // sync until the next sync puts them on the clock.
  void FlushWithSync()
  {
    m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_STARTING;
    m_CurrentVideo.syncState = IDVDStreamPlayer::SYNC_STARTING;
  }
  void Sync()
  {
    m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_INSYNC;
    m_CurrentVideo.syncState = IDVDStreamPlayer::SYNC_INSYNC;
  }

  ProcessInfo info;
  ProcessInfo* m_processInfo = &info;
  InputStream input;
  InputStream* m_pInputStream = &input;
  State m_State;
  int m_playSpeed = DVD_PLAYSPEED_PAUSE;
  CurrentStream m_CurrentAudio;
  CurrentStream m_CurrentVideo;
  Messenger m_messenger;
  unsigned int m_restoreSeekTaken = 0;
  unsigned int m_restoreSeekPending = 0;
  bool m_displayLost = false;
};

#include "RestoreSeek_process.inc"

// One pass of the player's loop: the restore seek, then the messages, each handled by `handle`.
template<typename Handle>
void Pass(Player& p, Handle handle)
{
  p.ProcessRestoreSeek();
  while (!p.m_messenger.queue.empty())
    handle(p, p.m_messenger.Take());
}

void Seek(Player& p, const std::shared_ptr<CDVDMsg>&)
{
  p.FlushWithSync();
}

void Ignore(Player&, const std::shared_ptr<CDVDMsg>&)
{
}

} // namespace

// Paused and seekable: one accurate, synced, unannounced seek to the time on screen. Not said
// while it waits in the queue nor while the streams it flushed wait for their sync; said at it.
TEST(RestoreSeek, IsSaidOnceTheSeeksStreamsAreOnTheClock)
{
  Player p;
  const unsigned int ask = p.info.AskRestoreSeek();
  p.ProcessRestoreSeek();
  ASSERT_EQ(p.m_messenger.queue.size(), 1u);
  const auto& seek = static_cast<const CDVDMsgPlayerSeek&>(*p.m_messenger.queue.front());
  EXPECT_EQ(seek.type, CDVDMsg::PLAYER_SEEK);
  EXPECT_EQ(seek.mode.time, 1234567);
  EXPECT_TRUE(seek.mode.backward);
  EXPECT_TRUE(seek.mode.accurate);
  EXPECT_TRUE(seek.mode.trickplay);
  EXPECT_TRUE(seek.mode.sync);
  EXPECT_LT(p.info.made, ask);

  Seek(p, p.m_messenger.Take());
  for (int pass = 0; pass < 3; ++pass)
  {
    Pass(p, Ignore);
    EXPECT_LT(p.info.made, ask);
  }
  p.m_CurrentVideo.syncState = IDVDStreamPlayer::SYNC_INSYNC; // one stream alone is not enough
  Pass(p, Ignore);
  EXPECT_LT(p.info.made, ask);
  p.Sync();
  Pass(p, Ignore);
  EXPECT_EQ(p.info.made, ask);
  EXPECT_EQ(p.m_restoreSeekPending, 0u);
}

// The seek handled with nothing to flush (no demuxer at the time, or given up because the stream
// can no longer seek): the streams are still on the clock, said at the next pass.
TEST(RestoreSeek, ASeekThatFlushedNothingIsSaidAtOnce)
{
  Player p;
  const unsigned int ask = p.info.AskRestoreSeek();
  Pass(p, Ignore);
  EXPECT_LT(p.info.made, ask);
  Pass(p, Ignore);
  EXPECT_EQ(p.info.made, ask);
}

// The seek dropped from the queue unhandled (the queue flushed, or a later seek in the queue
// handled in its place): said at that one's sync, or at once when there is nothing to sync.
TEST(RestoreSeek, ASeekReplacedIsSaidAtTheSyncOfWhatReplacedIt)
{
  Player p;
  const unsigned int ask = p.info.AskRestoreSeek();
  p.ProcessRestoreSeek();
  p.m_messenger.Put(std::make_shared<CDVDMsg>(CDVDMsg::PLAYER_SEEK_CHAPTER));
  // the chapter seek still queued: not said, whatever the streams' state
  p.m_messenger.queue.pop_front();
  p.ProcessRestoreSeek();
  EXPECT_LT(p.info.made, ask);
  Seek(p, p.m_messenger.Take());
  Pass(p, Ignore);
  EXPECT_LT(p.info.made, ask);
  p.Sync();
  Pass(p, Ignore);
  EXPECT_EQ(p.info.made, ask);

  Player q;
  const unsigned int dropped = q.info.AskRestoreSeek();
  q.ProcessRestoreSeek();
  q.m_messenger.queue.clear();
  q.ProcessRestoreSeek();
  EXPECT_EQ(q.info.made, dropped);
}

// A stream the player does not have is not waited for: an audio-only film is said at its audio's
// sync.
TEST(RestoreSeek, AStreamThePlayerDoesNotHaveIsNotWaitedFor)
{
  Player p;
  p.m_CurrentVideo.id = -1;
  const unsigned int ask = p.info.AskRestoreSeek();
  Pass(p, Seek);
  p.m_CurrentVideo.syncState = IDVDStreamPlayer::SYNC_STARTING;
  p.m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_WAITSYNC;
  Pass(p, Ignore);
  EXPECT_LT(p.info.made, ask);
  p.m_CurrentAudio.syncState = IDVDStreamPlayer::SYNC_INSYNC;
  Pass(p, Ignore);
  EXPECT_EQ(p.info.made, ask);
}

// Nothing to seek: a film playing, one that cannot be sought or is live, one with no audio. Said
// made at once, no seek queued.
TEST(RestoreSeek, NothingToSeekIsSaidAtOnce)
{
  const auto check = [](auto setup)
  {
    Player p;
    setup(p);
    const unsigned int ask = p.info.AskRestoreSeek();
    p.ProcessRestoreSeek();
    EXPECT_TRUE(p.m_messenger.queue.empty());
    EXPECT_EQ(p.info.made, ask);
  };
  check([](Player& p) { p.m_playSpeed = DVD_PLAYSPEED_NORMAL; });
  check([](Player& p) { p.m_State.canseek = false; });
  check([](Player& p) { p.input.realtime = true; });
  check([](Player& p) { p.m_CurrentAudio.id = -1; });
}

// Two asks before the first is made: one seek each, and the second's sync says both.
TEST(RestoreSeek, ALaterAskCoversAnEarlierOne)
{
  Player p;
  const unsigned int first = p.info.AskRestoreSeek();
  Pass(p, Seek);
  const unsigned int second = p.info.AskRestoreSeek();
  Pass(p, Seek);
  EXPECT_LT(p.info.made, first);
  p.Sync();
  Pass(p, Ignore);
  EXPECT_EQ(p.info.made, second);
  EXPECT_GT(second, first);
}

// A stream that never syncs: the seek's streams are flushed and nothing puts them on the clock
// again, as while the display is lost (OnLostDisplay pauses the stream players, and the player's
// loop handles no message until the display is back; it runs the restore seek alone). Waited for
// while the display is there; the wait ends at the loss, the seek kept for the display's return.
TEST(RestoreSeek, AStreamThatNeverSyncsIsNotWaitedForOnceTheDisplayIsLost)
{
  Player p;
  const unsigned int ask = p.info.AskRestoreSeek();
  Pass(p, Seek);
  for (int pass = 0; pass < 100; ++pass)
  {
    Pass(p, Ignore);
    ASSERT_LT(p.info.made, ask);
  }
  p.m_displayLost = true;
  p.ProcessRestoreSeek(); // the lost display's pass: no message handled
  EXPECT_EQ(p.info.made, ask);
  EXPECT_EQ(p.m_restoreSeekPending, 0u);
}

// An ask made while the display is lost: its seek is queued for the display's return, and the
// ask is said made at once, with nothing left to wait for once the display is back.
TEST(RestoreSeek, AnAskWhileTheDisplayIsLostIsSaidAtOnceItsSeekKept)
{
  Player p;
  p.m_displayLost = true;
  const unsigned int ask = p.info.AskRestoreSeek();
  p.ProcessRestoreSeek();
  EXPECT_EQ(p.info.made, ask);
  ASSERT_EQ(p.m_messenger.queue.size(), 1u);
  EXPECT_EQ(p.m_messenger.queue.front()->type, CDVDMsg::PLAYER_SEEK);
  EXPECT_EQ(p.m_restoreSeekPending, 0u);

  p.m_displayLost = false;
  Pass(p, Seek); // the display back: the seek is made, its streams flushed
  EXPECT_EQ(p.m_restoreSeekPending, 0u);
  EXPECT_EQ(p.info.made, ask);
}

// The player's loop while the display is lost runs the restore seek, and nothing else of its
// pass but its sleep: read from the patched tree.
TEST(RestoreSeek, TheLostDisplaysPassRunsTheRestoreSeek)
{
  std::ifstream file(std::string(KODI_SOURCE_DIR) + "/xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  std::stringstream text;
  text << file.rdbuf();
  const std::string player = text.str();
  const size_t lost = player.find("    if (m_displayLost)\n    {");
  ASSERT_NE(lost, std::string::npos);
  const size_t sleep = player.find("CThread::Sleep(50ms);\n        continue;", lost);
  ASSERT_NE(sleep, std::string::npos);
  const size_t seek = player.find("ProcessRestoreSeek();", lost);
  EXPECT_LT(seek, sleep);
}
