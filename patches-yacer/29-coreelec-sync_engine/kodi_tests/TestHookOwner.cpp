/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// 29_27: a codec's hooks on its player's process info stay its successor's when the codec
// playing closes after the successor put them (a film opened while another plays). The
// registry itself (utils/AMLHookOwner.h, header-only); where the AML codec claims and releases,
// read from the patched tree.

#include "utils/AMLHookOwner.h"

#include <atomic>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include <gtest/gtest.h>

namespace
{
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_SOURCE_DIR) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

// a process info's hooks, as the codecs put and clear them
struct Player
{
  const void* hooks = nullptr;
};
} // namespace

// From stopped: the one codec claims, puts, and clears its own on close
TEST(HookOwner, ACodecAloneClearsItsOwn)
{
  Player p;
  int codec = 0;
  AMLHookOwner::Claim(&p, &codec);
  p.hooks = &codec;
  EXPECT_TRUE(AMLHookOwner::Release(&p, &codec, [&] { p.hooks = nullptr; }));
  EXPECT_EQ(p.hooks, nullptr);
  EXPECT_FALSE(AMLHookOwner::Holds(&p, &codec));
}

// Opened while another plays: the successor is made (claims, puts) before the one playing closes;
// that close leaves the successor's hooks, and the successor's own close clears them
TEST(HookOwner, ASuccessorsHooksOutliveThePredecessorsClose)
{
  Player p;
  int old = 0;
  int next = 0;
  AMLHookOwner::Claim(&p, &old);
  p.hooks = &old;
  AMLHookOwner::Claim(&p, &next);
  p.hooks = &next;
  EXPECT_FALSE(AMLHookOwner::Release(&p, &old, [&] { p.hooks = nullptr; }));
  EXPECT_EQ(p.hooks, &next);
  EXPECT_TRUE(AMLHookOwner::Holds(&p, &next));
  EXPECT_TRUE(AMLHookOwner::Release(&p, &next, [&] { p.hooks = nullptr; }));
  EXPECT_EQ(p.hooks, nullptr);
}

// Two players: one's codecs never touch the other's hooks
TEST(HookOwner, PlayersAreApart)
{
  Player a;
  Player b;
  int ca = 0;
  int cb = 0;
  AMLHookOwner::Claim(&a, &ca);
  AMLHookOwner::Claim(&b, &cb);
  EXPECT_FALSE(AMLHookOwner::Release(&a, &cb, [] {}));
  EXPECT_TRUE(AMLHookOwner::Release(&a, &ca, [] {}));
  EXPECT_TRUE(AMLHookOwner::Holds(&b, &cb));
  EXPECT_TRUE(AMLHookOwner::Release(&b, &cb, [] {}));
}

// The close racing the successor's claim (two threads, many rounds): the hooks end up the
// successor's every time, or cleared only before its claim and put again by it
TEST(HookOwner, ACloseRacingAClaimNeverLeavesTheSuccessorWithout)
{
  for (int round = 0; round < 2000; ++round)
  {
    std::atomic<const void*> hooks{nullptr};
    int old = 0;
    int next = 0;
    AMLHookOwner::Claim(&hooks, &old);
    hooks = &old;
    std::thread closer([&] { AMLHookOwner::Release(&hooks, &old, [&] { hooks = nullptr; }); });
    AMLHookOwner::Claim(&hooks, &next);
    hooks = &next;
    closer.join();
    ASSERT_EQ(hooks.load(), &next) << round;
    AMLHookOwner::Release(&hooks, &next, [] {});
  }
}

// The AML codec claims before its first hook and clears all of them only through Release
TEST(HookOwnerSeam, TheAmlCodecClaimsAndReleases)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  const size_t claim = src.find("AMLHookOwner::Claim(&m_processInfo, this);");
  const size_t first = src.find("m_processInfo.SetPresentationPhase(\n");
  ASSERT_NE(claim, std::string::npos);
  ASSERT_NE(first, std::string::npos);
  EXPECT_LT(claim, first);
  const size_t dtor = src.find("CAMLCodec::~CAMLCodec()");
  const size_t release = src.find("AMLHookOwner::Release(&m_processInfo, this,", dtor);
  ASSERT_NE(release, std::string::npos);
  for (const char* hook : {"SetPresentationPhase(nullptr)", "SetTimedResume(nullptr)",
                           "SetTimedStart(nullptr)", "SetResumeLeadIn(nullptr)",
                           "SetGridResume(nullptr)", "SetClockPlacer(nullptr)",
                           "SetPlatformHooks(nullptr, nullptr)"})
  {
    const size_t at = src.find(hook, dtor);
    ASSERT_NE(at, std::string::npos) << hook;
    EXPECT_GT(at, release) << hook;
    // the only clear of it in the file
    EXPECT_EQ(src.find(hook), at) << hook;
  }
}
