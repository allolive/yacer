/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Blu-ray 3D subtitle depth: upstream's reader of the offset metadata an MVC
 *  access unit opening a GOP carries in an SEI, and our rule on what it reads
 *  (AMLSubtitleDepth.h). Where the rule gives no depth the depth setting stands
 *  in; where it gives one, the disc's depth replaces the setting.
 */

#include "cores/VideoPlayer/DVDCodecs/Video/AMLSubtitleDepth.h"
#include "cores/VideoPlayer/DVDInputStreams/Bluray3dSubtitlePlane.h"
#include "utils/MVCOffsetMetadata.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace
{
constexpr double FRAME = 41708.0; // 23.976 fps in DVD time

// an Annex-B access unit: an SEI NAL with one user_data_unregistered message
// holding the offset metadata, offsets[sequence][frame], then a slice
std::vector<uint8_t> AccessUnit(const std::vector<std::vector<int>>& offsets)
{
  std::vector<uint8_t> payload = {0x17, 0xee, 0x8c, 0x60, 0xf8, 0x4d, 0x11, 0xd9, 0x8c, 0xd6,
                                  0x08, 0x00, 0x20, 0x0c, 0x9a, 0x66, 'O',  'F',  'M',  'D',
                                  0,    0,    0,    0,    0,    0};
  payload.push_back(static_cast<uint8_t>(offsets.size()));
  payload.push_back(static_cast<uint8_t>(offsets.empty() ? 0 : offsets[0].size()));
  payload.push_back(0);
  payload.push_back(0);
  for (const auto& sequence : offsets)
    for (int v : sequence)
      payload.push_back(static_cast<uint8_t>(v < 0 ? 0x80 | -v : v));
  std::vector<uint8_t> rbsp = {0x05, static_cast<uint8_t>(payload.size())};
  rbsp.insert(rbsp.end(), payload.begin(), payload.end());
  rbsp.push_back(0x80);

  std::vector<uint8_t> au = {0, 0, 0, 1, 0x06};
  int zeros = 0;
  for (uint8_t b : rbsp)
  {
    if (zeros >= 2 && b <= 3)
    {
      au.push_back(0x03);
      zeros = 0;
    }
    au.push_back(b);
    zeros = b == 0 ? zeros + 1 : 0;
  }
  // a slice, so the SEI ends where a NAL starts
  au.insert(au.end(), {0, 0, 0, 1, 0x01, 0x88, 0x80});
  return au;
}

const std::vector<uint8_t> SLICE = {0, 0, 0, 1, 0x01, 0x88, 0x80};

// the fields of libbluray's MPLS_STREAM the player reads for a subtitle stream's sequence
struct Stream
{
  char lang[4];
  uint8_t ss_offset_sequence_id;
};

// Kodi's CLanguageTag where the rule reads it: Parse, Matches, IsUndetermined. Which notations
// name one language (fre, fra, fr) is CLanguageTag's to answer, not the rule's; this one
// compares codes.
struct Language
{
  std::string code;
  static Language Parse(const std::string& text) { return {text}; }
  bool Matches(const Language& other) const { return code == other.code; }
  bool IsUndetermined() const { return code.empty() || code == "und"; }
};

// the play item's PG and text subtitle streams, in stream number order
const std::vector<Stream> STREAMS = {
    {"eng", 1}, {"fre", 2}, {"fre", 3}, {"ger", BLURAY3D::NO_SEQUENCE}, {"spa", 4}};

// what CVideoPlayer hands the decoder with a video packet (Get3dSubtitlePlane)
int Plane(int own, bool outside, const std::string& language, const std::vector<Stream>& streams)
{
  return BLURAY3D::SubtitlePlane(own, outside, Language{language},
                                 std::span<const Stream>(streams));
}

// a decoder feeding the reader and the rule as DVDVideoCodecAmlogic does
struct Decoder
{
  CMVCOffsetMetadata offsets;
  CAMLSubtitleDepthRule rule;

  // a GOP of `frames` pictures from `start`, its table on its first access unit
  void Gop(double start, const std::vector<std::vector<int>>& table, int frames)
  {
    for (int i = 0; i < frames; i++)
    {
      const std::vector<uint8_t> au = i == 0 ? AccessUnit(table) : SLICE;
      offsets.Parse(au.data(), au.size());
      offsets.Commit(start + i * FRAME);
    }
  }

  std::optional<int> Subtitle(double pts, int sequence)
  {
    return rule.Depth(sequence, offsets.GetDepth(pts, sequence));
  }
};
} // namespace

TEST(MvcSubtitleDepth, ADiscDepthIsGivenPerPicture)
{
  Decoder d;
  d.Gop(0, {{-3, 4, 5}}, 3);
  EXPECT_EQ(-3, d.Subtitle(0, 0));
  EXPECT_EQ(4, d.Subtitle(FRAME, 0));
  EXPECT_EQ(5, d.Subtitle(2 * FRAME, 0));
}

TEST(MvcSubtitleDepth, OnlyZerosAreNoDepthSoTheSettingStandsIn)
{
  Decoder d;
  d.Gop(0, {{0, 0, 0}, {7, 7, 7}}, 3);
  EXPECT_EQ(std::nullopt, d.Subtitle(0, 0));
  EXPECT_EQ(std::nullopt, d.Subtitle(2 * FRAME, 0));
  // the other sequence has given a value: it is a depth
  EXPECT_EQ(7, d.Subtitle(2 * FRAME, 1));
}

TEST(MvcSubtitleDepth, OnceTheDiscGivesADepthItsZerosAreDepthsToo)
{
  Decoder d;
  d.Gop(0, {{0, 0}}, 2);
  EXPECT_EQ(std::nullopt, d.Subtitle(0, 0));
  d.Gop(2 * FRAME, {{6, 0}}, 2);
  EXPECT_EQ(6, d.Subtitle(2 * FRAME, 0));
  EXPECT_EQ(0, d.Subtitle(3 * FRAME, 0));
  d.Gop(4 * FRAME, {{0, 0}}, 2);
  EXPECT_EQ(0, d.Subtitle(4 * FRAME, 0));
}

TEST(MvcSubtitleDepth, WhatADiscGaveIsKeptThroughASeek)
{
  Decoder d;
  d.Gop(0, {{9}}, 1);
  EXPECT_EQ(9, d.Subtitle(0, 0));
  d.offsets.Reset(); // DVDVideoCodecAmlogic::Reset, a seek
  d.Gop(100 * FRAME, {{0, 0}}, 2);
  EXPECT_EQ(0, d.Subtitle(100 * FRAME, 0));
}

TEST(MvcSubtitleDepth, NoSequenceNoDepth)
{
  Decoder d;
  d.Gop(0, {{5}}, 1);
  EXPECT_EQ(std::nullopt, d.Subtitle(0, CMVCOffsetMetadata::NO_PLANE));
  EXPECT_EQ(std::nullopt,
            d.rule.Depth(CAMLSubtitleDepthRule::SEQUENCES, 5)); // beyond any table
  // a sequence the table does not have reads as 0 upstream: no depth
  EXPECT_EQ(std::nullopt, d.Subtitle(0, 3));
}

TEST(MvcSubtitleDepth, AMenusOwnSequenceIsReadBesideTheSubtitles)
{
  // the menu (06) reads its sequence from the same table, flat without one
  Decoder d;
  d.Gop(0, {{2, 2}, {-8, -9}}, 2);
  EXPECT_EQ(2, d.Subtitle(FRAME, 0));
  EXPECT_EQ(-9, d.offsets.GetDepth(FRAME, 1));
  EXPECT_EQ(0, d.offsets.GetDepth(FRAME, 5));
}

TEST(MvcSubtitleDepth, AFileOnADiscTakesTheSequenceOfTheDiscStreamInItsLanguage)
{
  // an external subtitle has no plane of its own (-1); the first stream in its language wins
  EXPECT_EQ(2, Plane(-1, true, "fre", STREAMS));
  EXPECT_EQ(4, Plane(-1, true, "spa", STREAMS));
  // a stream in its language that names no sequence is passed over
  EXPECT_EQ(1, Plane(-1, true, "ger", STREAMS));

  // and that sequence's depth is the subtitle's, not the setting
  Decoder d;
  d.Gop(0, {{0, 0}, {1, 1}, {6, 5}, {9, 9}, {2, 2}}, 2);
  EXPECT_EQ(6, d.Subtitle(0, Plane(-1, true, "fre", STREAMS)));
}

TEST(MvcSubtitleDepth, AFileInNoLanguageOfTheDiscTakesTheFirstSequence)
{
  // stream number 1, the disc's default, when it names one
  EXPECT_EQ(1, Plane(-1, true, "jpn", STREAMS));
  EXPECT_EQ(1, Plane(-1, true, "", STREAMS));
  // a file whose language is unknown does not match a disc stream declared unknown
  EXPECT_EQ(1, Plane(-1, true, "und", {{"eng", 1}, {"und", 5}}));
  // else the first stream that names one
  EXPECT_EQ(3, Plane(-1, true, "jpn", {{"eng", BLURAY3D::NO_SEQUENCE}, {"fre", 3}}));
}

TEST(MvcSubtitleDepth, AFileOnADiscWithNoSequencesKeepsTheSetting)
{
  const std::vector<Stream> none = {{"eng", BLURAY3D::NO_SEQUENCE},
                                    {"fre", BLURAY3D::NO_SEQUENCE}};
  EXPECT_EQ(CMVCOffsetMetadata::NO_PLANE, Plane(-1, true, "fre", none));
  EXPECT_EQ(CMVCOffsetMetadata::NO_PLANE, Plane(-1, true, "fre", {}));

  Decoder d;
  d.Gop(0, {{5}}, 1);
  EXPECT_EQ(std::nullopt, d.Subtitle(0, Plane(-1, true, "fre", none)));
}

TEST(MvcSubtitleDepth, ASubtitleWithItsOwnSequenceKeepsIt)
{
  // an MKV or MKS subtitle's 3d-plane tag, a disc stream's playlist entry
  EXPECT_EQ(7, Plane(7, true, "fre", STREAMS));
  EXPECT_EQ(0, Plane(0, true, "eng", STREAMS));
  EXPECT_EQ(3, Plane(3, false, "fre", STREAMS));
  // a disc stream its playlist gives no sequence stays without one
  EXPECT_EQ(-1, Plane(-1, false, "fre", STREAMS));
}
