/*
 *  Copyright (C) 2026 Team CoreELEC
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// The sync engine's page goes out for every frame handed over (29_06): from
// the driver's stamp of the picture when CAMLLatency takes one (18_66), else
// from the pts_video and vblank pairing. A model of the player runs a long
// sequence through the same header the code uses (FirstShow, ClockAt, MaxAgeUs,
// PageSource) and counts what each hand-over publishes.

#include "cores/VideoPlayer/DVDCodecs/Video/AMLPicProbe.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

using namespace AMLPicProbe;

namespace
{
struct Count
{
  int handovers = 0;
  int picture = 0;
  int pairing = 0;
  int none = 0;
  int stalePicture = 0; // a picture page for a picture from before a discontinuity
  int turnedAway = 0;   // a picture newly on screen since a discontinuity, refused as too old
};

// The player: the clock runs at speed 1 from base at raw time start; frame i is
// due at i * frame (us) and first shows at the first vsync at or after it; it
// is handed over pipeline refreshes before that vsync, which is when
// CAMLLatency::Update runs. The reader thread has every line up to then.
class Player
{
public:
  // blankUs: the picture's first active line leaves the encoder that long
  // after its vsync, which is when the driver stamps it
  Player(double fps, double hz, bool oldLimit, double blankUs = 0.0, double maxAheadUs = -1.0)
    : m_frame(1e6 / fps),
      m_period(1e6 / hz),
      m_fps(fps),
      m_oldLimit(oldLimit),
      m_blank(blankUs),
      m_maxAhead(maxAheadUs < 0.0 ? 1e6 / hz : maxAheadUs)
  {
  }

  //! play for seconds from the clock's current position
  void Play(double seconds, Count& c)
  {
    const double end = m_clock + seconds * 1e6;
    while (m_clock < end)
    {
      const double due = m_ptsBase + m_index * m_frame;
      // the vsync it first shows at, on the raw time line
      const double rawDue = m_raw + (due - m_clock);
      const double show = std::ceil((rawDue - m_vsync0) / m_period - 1e-9) * m_period + m_vsync0;
      const double handover = show - PIPELINE * m_period + 1.0;
      // the reader sees every vsync up to the hand-over; the newest first-shown
      // picture is the one the last vsync before it started
      for (; m_nextVsync <= handover; m_nextVsync += m_period)
        Feed(m_nextVsync);
      // advance both clocks to the hand-over
      m_clock += handover - m_raw;
      m_raw = handover;
      Handover(c);
      m_shows.push_back({show, due});
      ++m_index;
    }
  }

  //! a pause: no hand-over, the picture held, the clock stopped; a
  //! discontinuity at both ends
  void Pause(double seconds)
  {
    m_disturbed = m_raw;
    for (const double end = m_raw + seconds * 1e6; m_nextVsync <= end; m_nextVsync += m_period)
      Feed(m_nextVsync);
    m_raw += seconds * 1e6;
    m_disturbed = m_raw;
  }

  //! a seek: the clock and the frames jump, a discontinuity; the pictures queued
  //! before it are gone
  void Seek(double toUs)
  {
    m_disturbed = m_raw;
    m_shows.clear();
    m_clock = toUs;
    m_ptsBase = toUs;
    m_index = 0;
  }

private:
  static constexpr int PIPELINE = 2;

  struct Show
  {
    double raw;
    double pts;
  };

  void Feed(double vsync)
  {
    // the frame on screen from this vsync: the newest queued one shown by now
    uint32_t pts = m_onScreen;
    while (!m_shows.empty() && m_shows.front().raw <= vsync)
    {
      pts = static_cast<uint32_t>(std::llround(m_shows.front().pts * 0.09));
      m_shows.erase(m_shows.begin());
    }
    m_onScreen = pts;
    Line l;
    l.ns = static_cast<uint64_t>((vsync + m_blank) * 1000.0);
    l.pts = pts;
    if (m_first.Feed(l))
    {
      m_shown = l;
      ++m_shownSeq;
    }
  }

  void Handover(Count& c)
  {
    ++c.handovers;
    bool taken = false;
    double tPic = 0.0;
    if (m_shownSeq != m_usedSeq)
    {
      m_usedSeq = m_shownSeq;
      tPic = static_cast<double>(m_shown.ns) / 1000.0;
      const double maxAge = m_oldLimit ? 2.0 * m_period : MaxAgeUs(m_period, m_fps);
      taken = ClockAt(m_clock, 1.0, m_raw, tPic, m_disturbed, maxAge, m_maxAhead).has_value();
      if (!taken && tPic > m_disturbed)
        ++c.turnedAway;
    }
    switch (PageSource(taken, true))
    {
      case PageFrom::PICTURE:
        ++c.picture;
        if (tPic <= m_disturbed)
          ++c.stalePicture;
        break;
      case PageFrom::PAIRING:
        ++c.pairing;
        break;
      case PageFrom::NONE:
        ++c.none;
        break;
    }
  }

  const double m_frame, m_period, m_fps;
  const bool m_oldLimit;
  const double m_blank, m_maxAhead;
  double m_clock = 0.0;      // Kodi's clock, us
  double m_raw = 1.0e9;      // CLOCK_MONOTONIC_RAW, us
  double m_vsync0 = 1.0e9 + 1234.5;
  double m_nextVsync = 1.0e9 + 1234.5;
  double m_ptsBase = 0.0;
  int64_t m_index = 0;
  double m_disturbed = 0.0;
  std::vector<Show> m_shows;
  uint32_t m_onScreen = 0;
  FirstShow m_first;
  Line m_shown;
  uint64_t m_shownSeq = 0, m_usedSeq = 0;
};

Count RunSequence(double fps, double hz, bool oldLimit = false, double blankUs = 0.0,
                  double maxAheadUs = -1.0)
{
  Player p(fps, hz, oldLimit, blankUs, maxAheadUs);
  Count c;
  p.Play(60, c);
  p.Pause(10);
  p.Play(30, c);
  p.Seek(1800e6);
  p.Play(30, c);
  p.Pause(3);
  p.Play(20, c);
  return c;
}
} // namespace

TEST(SyncPageSource, EveryHandoverPublishesAtEveryRate)
{
  for (const auto& [fps, hz] : std::vector<std::pair<double, double>>{
           {24000.0 / 1001, 24000.0 / 1001}, {24, 24}, {24000.0 / 1001, 60000.0 / 1001},
           {24, 120}, {24000.0 / 1001, 120000.0 / 1001}, {50, 50}, {60, 60}, {25, 50}})
  {
    const Count c = RunSequence(fps, hz);
    SCOPED_TRACE(testing::Message() << fps << " fps at " << hz << " Hz");
    EXPECT_GT(c.handovers, 100);
    EXPECT_EQ(c.none, 0);
    EXPECT_EQ(c.picture + c.pairing, c.handovers);
    // every picture newly on screen gives its stamp, at film and high refresh
    // alike; under pulldown a hand-over can come before the next picture
    // shows, and that one goes out from the pairing
    EXPECT_EQ(c.turnedAway, 0);
    EXPECT_GE(c.picture, c.handovers * 3 / 4);
    EXPECT_EQ(c.stalePicture, 0);
  }
}

TEST(SyncPageSource, TheOldLimitTookNoStampWhereAFrameSpansSeveralRefreshes)
{
  // two refreshes: at 24p on 120 Hz the newest picture is older at every
  // hand-over, so a page waiting for a stamp never went out
  const Count old = RunSequence(24, 120, true);
  EXPECT_EQ(old.picture, 0);
  EXPECT_GT(old.turnedAway, old.handovers / 2);
  EXPECT_EQ(old.pairing, old.handovers); // the page goes out all the same
}

TEST(SyncPageSource, APollTooOldToPairPublishesOnlyAStamp)
{
  EXPECT_EQ(PageSource(true, false), PageFrom::PICTURE);
  EXPECT_EQ(PageSource(false, false), PageFrom::NONE);
  EXPECT_EQ(PageSource(false, true), PageFrom::PAIRING);
  EXPECT_EQ(PageSource(true, true), PageFrom::PICTURE);
}

TEST(SyncPageSource, MaxAgeIsTwoFramesOrTwoRefreshes)
{
  EXPECT_NEAR(MaxAgeUs(1e6 / 120, 24), 2e6 / 24, 1e-6);
  EXPECT_NEAR(MaxAgeUs(1e6 / 24, 24), 2e6 / 24, 1e-6);
  EXPECT_NEAR(MaxAgeUs(1e6 / 24, 0), 2e6 / 24, 1e-6); // no rate known: refreshes
  EXPECT_NEAR(MaxAgeUs(1e6 / 24, 60), 2e6 / 24, 1e-6); // a refresh longer than a frame
}

TEST(SyncPageSource, AFirstLineStillToComeGivesItsStamp)
{
  // 1080p24: the first active line about 1.5 ms after the vsync; the hand-over
  // runs just after the vsync, so the newest picture's first line is still to
  // come at nearly every hand-over
  const Count now = RunSequence(24000.0 / 1001, 24000.0 / 1001, false, 1500.0);
  EXPECT_EQ(now.turnedAway, 0);
  EXPECT_GE(now.picture, now.handovers * 3 / 4);
  // refusing anything ahead, as before: no stamp at all at 24p on 24 Hz
  const Count before = RunSequence(24000.0 / 1001, 24000.0 / 1001, false, 1500.0, 0.0);
  EXPECT_EQ(before.picture, 0);
  EXPECT_EQ(before.pairing, before.handovers); // the page goes out from the pairing
}
