/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "utils/AMLSyncEngine.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <gtest/gtest.h>

using namespace AMLSyncEngine;

namespace
{

class SyncPage : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/yse-page-XXXXXX";
    ASSERT_NE(mkdtemp(tmpl), nullptr);
    m_dir = tmpl;
    m_path = m_dir + "/page";
  }
  void TearDown() override
  {
    unlink(m_path.c_str());
    rmdir(m_dir.c_str());
  }
  std::string m_dir;
  std::string m_path;
};

} // namespace

// yse_shm.h struct yse_kpage, as the engine's test/yse_layout prints it
TEST(SyncPageLayout, IsTheEnginesKPage)
{
  EXPECT_EQ(sizeof(Page), 152u);
  EXPECT_EQ(offsetof(Page, seq), 8u);
  EXPECT_EQ(offsetof(Page, flush_gen), 12u);
  EXPECT_EQ(offsetof(Page, gen), 16u);
  EXPECT_EQ(offsetof(Page, sync_state), 20u);
  EXPECT_EQ(offsetof(Page, display_mode), 24u);
  EXPECT_EQ(offsetof(Page, session_active), 28u);
  EXPECT_EQ(offsetof(Page, aim_ns), 32u);
  EXPECT_EQ(offsetof(Page, t_vblank_mono_ns), 40u);
  EXPECT_EQ(offsetof(Page, pts_us), 48u);
  EXPECT_EQ(offsetof(Page, clock_us), 56u);
  EXPECT_EQ(offsetof(Page, clock_raw_ns), 64u);
  EXPECT_EQ(offsetof(Page, clock_speed), 72u);
  EXPECT_EQ(offsetof(Page, pair_mono_ns), 80u);
  EXPECT_EQ(offsetof(Page, pair_raw_ns), 88u);
  EXPECT_EQ(offsetof(Page, err_k_us), 96u);
  EXPECT_EQ(offsetof(Page, pub_count), 104u);
  EXPECT_EQ(offsetof(Page, start_seq), 112u);
  EXPECT_EQ(offsetof(Page, start_kind), 116u);
  EXPECT_EQ(offsetof(Page, start_frame), 120u);
  EXPECT_EQ(offsetof(Page, start_grid_ns), 128u);
  EXPECT_EQ(offsetof(Page, start_period_ns), 136u);
  EXPECT_EQ(offsetof(Page, start_offset_ns), 144u);
  EXPECT_EQ(PAGE_MAGIC, 0x31475059u);
  EXPECT_EQ(PROTO, 4u);
  EXPECT_STREQ(PAGE_PATH, "/run/yse/page");
}

TEST_F(SyncPage, CreatedEmptyAndMarkedLast)
{
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_path));
  const auto p = w.Read();
  ASSERT_TRUE(p);
  EXPECT_EQ(p->magic, PAGE_MAGIC);
  EXPECT_EQ(p->proto, PROTO);
  EXPECT_EQ(p->flush_gen, 0u);
  EXPECT_EQ(p->gen, 0u);
  EXPECT_EQ(p->sync_state, SYNC_NONE);
  EXPECT_EQ(p->session_active, 0u);
  EXPECT_EQ(p->pub_count, 0u);
  EXPECT_EQ(p->seq % 2, 0u);
}

TEST_F(SyncPage, MarksCountWhatHappened)
{
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_path));
  w.Flushed();
  w.Flushed();
  w.NewGeneration();
  w.SetDisplayMode(7);
  w.SetDisplayMode(7); // the same mode again is no new generation
  w.SetSession(true);
  auto p = w.Read();
  ASSERT_TRUE(p);
  EXPECT_EQ(p->flush_gen, 2u);
  EXPECT_EQ(p->gen, 2u);
  EXPECT_EQ(p->display_mode, 7u);
  EXPECT_EQ(p->session_active, 1u);
  EXPECT_EQ(p->sync_state, SYNC_STARTING);

  w.SetAim(0.030);
  Picture pic;
  pic.t_vblank_mono_ns = 5;
  pic.clock_raw_ns = 6;
  pic.clock_speed = 1.0;
  w.Publish(pic, std::nullopt);
  p = w.Read();
  EXPECT_EQ(p->sync_state, SYNC_STARTING);
  EXPECT_EQ(p->pub_count, 1u);
  EXPECT_EQ(p->aim_ns, 30000000);
  w.Publish(pic, -1234);
  p = w.Read();
  EXPECT_EQ(p->sync_state, SYNC_SETTLED);
  EXPECT_EQ(p->err_k_us, -1234);
  EXPECT_EQ(p->pub_count, 2u);
  // a flush starts the sync again at once, before any frame
  w.Flushed();
  EXPECT_EQ(w.Read()->sync_state, SYNC_STARTING);
  w.SetSession(false);
  EXPECT_EQ(w.Read()->session_active, 0u);
}

// A stop or a restart of the clock: a new generation and the clock as it
// stands, at once; what the last frame published stays.
TEST_F(SyncPage, AClockStopAndRestartArePublishedAtOnce)
{
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_path));
  Picture pic;
  pic.t_vblank_mono_ns = 5000;
  pic.pts_us = 41000;
  pic.clock_us = 40000;
  pic.clock_raw_ns = 7000000;
  pic.clock_speed = 1.0;
  pic.pair_mono_ns = 11;
  pic.pair_raw_ns = 12;
  w.Publish(pic, -50);
  const auto before = w.Read();
  ASSERT_TRUE(before);

  w.ClockChanged(41250, 9000000, 0.0);
  auto p = w.Read();
  ASSERT_TRUE(p);
  EXPECT_EQ(p->gen, before->gen + 1);
  EXPECT_EQ(p->clock_us, 41250);
  EXPECT_EQ(p->clock_raw_ns, 9000000);
  EXPECT_EQ(p->clock_speed, 0.0);
  // the frame and its count are the last frame's
  EXPECT_EQ(p->t_vblank_mono_ns, 5000);
  EXPECT_EQ(p->pts_us, 41000);
  EXPECT_EQ(p->pair_mono_ns, 11);
  EXPECT_EQ(p->pair_raw_ns, 12);
  EXPECT_EQ(p->err_k_us, -50);
  EXPECT_EQ(p->pub_count, before->pub_count);
  EXPECT_EQ(p->flush_gen, before->flush_gen);
  // no frame delta from a stopped clock
  Picture stopped{p->t_vblank_mono_ns, p->pts_us, p->clock_us, p->clock_raw_ns, p->clock_speed,
                  p->pair_mono_ns, p->pair_raw_ns};
  EXPECT_FALSE(DeltaNs(stopped));

  // the restart: the frozen value, now running, stamped when it was read
  w.ClockChanged(41250, 5009000000, 1.001);
  p = w.Read();
  EXPECT_EQ(p->gen, before->gen + 2);
  EXPECT_EQ(p->clock_us, 41250);
  EXPECT_EQ(p->clock_raw_ns, 5009000000);
  EXPECT_DOUBLE_EQ(p->clock_speed, 1.001);
  EXPECT_EQ(p->pub_count, before->pub_count);
}

// A speed change can come before the page is open and after it is closed, and from the video
// thread while the window system opens or closes it: nothing is written then, nothing breaks
TEST_F(SyncPage, AClockChangeRacesTheOpenAndTheCloseSafely)
{
  CPageWriter w;
  w.ClockChanged(1, 2, 0.0); // never opened
  std::atomic<bool> stop{false};
  std::thread speed([&] {
    for (int64_t i = 0; !stop; ++i)
      w.ClockChanged(i, i, i % 2 ? 1.0 : 0.0);
  });
  for (int i = 0; i < 200; ++i)
  {
    ASSERT_TRUE(w.Open(m_path));
    EXPECT_TRUE(w.Read());
    w.Close();
  }
  stop = true;
  speed.join();
  w.ClockChanged(3, 4, 1.0); // closed
  EXPECT_FALSE(w.Read());
  ASSERT_TRUE(w.Open(m_path));
  const auto p = w.Read();
  ASSERT_TRUE(p);
  EXPECT_EQ(p->magic, PAGE_MAGIC);
}

TEST_F(SyncPage, AnotherKodiKeepsTheCounts)
{
  {
    CPageWriter w;
    ASSERT_TRUE(w.Open(m_path));
    w.Flushed();
    w.NewGeneration();
    w.SetSession(true);
    Picture pic;
    pic.pts_us = 99;
    w.Publish(pic, 1);
    w.Close();
  }
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_path));
  const auto p = w.Read();
  ASSERT_TRUE(p);
  // a reader compares counts with the last it saw: they never go back
  EXPECT_EQ(p->flush_gen, 1u);
  EXPECT_EQ(p->gen, 2u);
  EXPECT_EQ(p->pub_count, 1u);
  // the earlier Kodi's picture and session are gone
  EXPECT_EQ(p->session_active, 0u);
  EXPECT_EQ(p->pts_us, 0);
  EXPECT_EQ(p->sync_state, SYNC_NONE);
}

// A reader in another process (the engine) maps the file and reads it the
// way the engine's seq_read does; no read it accepts is ever torn.
TEST_F(SyncPage, AReaderNeverSeesATornSample)
{
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_path));
  const int fd = open(m_path.c_str(), O_RDONLY);
  ASSERT_GE(fd, 0);
  void* map = mmap(nullptr, sizeof(Page), PROT_READ, MAP_SHARED, fd, 0);
  ASSERT_NE(map, MAP_FAILED);
  const auto* page = static_cast<const Page*>(map);

  // The writer starts once the reader runs and goes on until the reader has
  // accepted enough reads, so neither thread's start order decides the result.
  constexpr int64_t SAMPLES = 200000;
  constexpr long ACCEPTED = 1000;
  std::atomic<bool> running{false};
  std::atomic<bool> done{false};
  std::atomic<long> accepted{0};
  long torn = 0;
  std::thread reader([&] {
    running.store(true, std::memory_order_release);
    while (!done.load(std::memory_order_acquire))
    {
      const uint32_t s1 = __atomic_load_n(&page->seq, __ATOMIC_ACQUIRE);
      if (s1 & 1)
        continue;
      Page c;
      std::memcpy(&c, page, sizeof(Page));
      std::atomic_thread_fence(std::memory_order_acquire);
      if (__atomic_load_n(&page->seq, __ATOMIC_RELAXED) != s1)
        continue;
      const int64_t k = c.pts_us;
      if (k == 0)
        continue; // the page as created, before the first sample
      accepted.fetch_add(1, std::memory_order_relaxed);
      if (c.t_vblank_mono_ns != k * 3 || c.clock_us != k * 5 || c.clock_raw_ns != k * 7 ||
          c.pair_mono_ns != k * 11 || c.pair_raw_ns != k * 13 ||
          c.clock_speed != static_cast<double>(k) + 0.5 || c.err_k_us != -k ||
          c.pub_count != static_cast<uint64_t>(k))
        ++torn;
    }
  });
  while (!running.load(std::memory_order_acquire))
    std::this_thread::yield();
  // a reader that never accepts a read keeps this going until ctest's timeout
  int64_t k = 0;
  while (k < SAMPLES || accepted.load(std::memory_order_relaxed) < ACCEPTED)
  {
    ++k;
    Picture pic;
    pic.pts_us = k;
    pic.t_vblank_mono_ns = k * 3;
    pic.clock_us = k * 5;
    pic.clock_raw_ns = k * 7;
    pic.pair_mono_ns = k * 11;
    pic.pair_raw_ns = k * 13;
    pic.clock_speed = static_cast<double>(k) + 0.5;
    w.Publish(pic, -k);
  }
  done.store(true, std::memory_order_release);
  reader.join();
  munmap(map, sizeof(Page));
  close(fd);
  EXPECT_EQ(torn, 0);
  EXPECT_GE(accepted.load(), ACCEPTED);
  EXPECT_EQ(w.Read()->pub_count, static_cast<uint64_t>(k));
}

// CAMLLatency::Update's alignment (11_02): clockNow - age - shownUs +
// RDMA_COMMIT_VBLANKS * period, with the last vblank `age` before now. The page
// carries instants instead; the engine's δ from them must be that alignment.
TEST(SyncPageDelta, IsCAMLLatencysAlignment)
{
  const double period = 1e6 / 23.976;
  const double nowMonoUs = 5'000'000'000.0; // MONOTONIC
  const int64_t monoAheadOfRawNs = 180'000'000; // as on a box
  const double age = 7'321.0;
  const double shownUs = 81'000'000.0;
  const double clockNow = 81'012'345.0;
  const double alignment = clockNow - age - shownUs + 1 * period;

  // the clock read again 300 us later, its stamp on RAW
  const double reread = 300.0;
  const auto rawAt = [&](double monoUs) {
    return static_cast<int64_t>(monoUs * 1000.0) - monoAheadOfRawNs;
  };
  const Picture p = PictureFromPairing(nowMonoUs - age, period, 1, shownUs, clockNow + reread,
                                       rawAt(nowMonoUs + reread), 1.0,
                                       static_cast<int64_t>((nowMonoUs + 50.0) * 1000.0),
                                       rawAt(nowMonoUs + 50.0));
  const auto delta = DeltaNs(p);
  ASSERT_TRUE(delta);
  // rounding to whole microseconds on the page: at most a microsecond each way
  EXPECT_NEAR(*delta, alignment * 1000.0, 1500.0);
}

TEST(SyncPageDelta, ASlowClockTakesLongerToReachTheFrame)
{
  Picture p;
  p.t_vblank_mono_ns = 1'004'000'000;
  p.pts_us = 2'002'000;
  p.clock_us = 2'000'000;
  p.clock_raw_ns = 1'000'000'000;
  p.clock_speed = 0.5;
  p.pair_mono_ns = 1'000'000'000;
  p.pair_raw_ns = 1'000'000'000;
  ASSERT_TRUE(DeltaNs(p));
  EXPECT_NEAR(*DeltaNs(p), 0.0, 1e-3);
  EXPECT_FALSE(DeltaNs(Picture{}));
}

TEST(SyncPageDelta, ModesAreTellApart)
{
  const uint32_t a = DisplayModeId(3840, 2160, 23.976f, 0);
  EXPECT_NE(a, 0u);
  EXPECT_EQ(a, DisplayModeId(3840, 2160, 23.976f, 0));
  EXPECT_NE(a, DisplayModeId(3840, 2160, 24.0f, 0));
  EXPECT_NE(a, DisplayModeId(1920, 1080, 23.976f, 0));
  EXPECT_NE(a, DisplayModeId(3840, 2160, 23.976f, 1));
}
