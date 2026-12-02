/* SPDX-License-Identifier: GPL-2.0-or-later */
// An HEVC seek on a stream that carries its parameter sets in band only at its
// start: the converter sends none with a later IDR, so CAMLCodec puts them in
// front of the first packet after a decoder reset.
#include "utils/BitstreamConverter.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

struct DoviRpuOpaque {};
namespace
{
using Bytes = std::vector<uint8_t>;

// HEVC NAL headers: type << 1, layer 0, temporal id 1
const Bytes vps{0x40, 1, 0x0C};
const Bytes sps{0x42, 1, 0x01};
const Bytes pps{0x44, 1, 0xC1};
const Bytes sei{0x4E, 1, 0x89, 0x18};
const Bytes idr{0x26, 1, 0xAF, 0x10};
const Bytes trail{0x02, 1, 0xD0, 0x20};

Bytes LengthPrefixed(const std::vector<Bytes>& nals)
{
  Bytes out;
  for (const auto& nal : nals)
  {
    const uint32_t size = nal.size();
    out.insert(out.end(), {uint8_t(size >> 24), uint8_t(size >> 16), uint8_t(size >> 8),
                           uint8_t(size)});
    out.insert(out.end(), nal.begin(), nal.end());
  }
  return out;
}


// What Open() makes of an hvcC: length-prefixed in, Annex-B out, the
// parameter sets ready to go in front of an IDR.
class Converter : public CBitstreamConverter
{
public:
  Converter()
  {
    m_to_annexb = true;
    m_convert_bitstream = true;
    m_codec = AV_CODEC_ID_HEVC;
    const Bytes params = Raw({vps, sps, pps});
    m_sps_pps_context.length_size = 4;
    m_sps_pps_context.sps_pps_data = static_cast<uint8_t*>(std::malloc(params.size()));
    std::memcpy(m_sps_pps_context.sps_pps_data, params.data(), params.size());
    m_sps_pps_context.size = params.size();
    m_sps_pps_context.first_idr = 1;
    m_sps_pps_context.idr_sps_pps_seen = 0;
  }
  //! the parameter sets as Open() stores them: each after a 4-byte start code
  static Bytes Raw(const std::vector<Bytes>& nals)
  {
    Bytes out;
    for (const auto& nal : nals)
    {
      out.insert(out.end(), {0, 0, 0, 1});
      out.insert(out.end(), nal.begin(), nal.end());
    }
    return out;
  }
  Bytes Feed(const std::vector<Bytes>& nals)
  {
    Bytes in = LengthPrefixed(nals);
    EXPECT_TRUE(Convert(in.data(), static_cast<int>(in.size())));
    return {GetConvertBuffer(), GetConvertBuffer() + GetConvertSize()};
  }
};

//! whether out holds the parameter sets in front of its IDR
bool ParamsBeforeIdr(const Bytes& out)
{
  const Bytes params = Converter::Raw({vps, sps, pps});
  const auto at = std::search(out.begin(), out.end(), params.begin(), params.end());
  const auto idrAt = std::search(out.begin(), out.end(), idr.begin(), idr.end());
  return at != out.end() && idrAt != out.end() && at < idrAt;
}

bool Contains(const Bytes& out, const Bytes& nal)
{
  return std::search(out.begin(), out.end(), nal.begin(), nal.end()) != out.end();
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_SOURCE_DIR) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
} // namespace

TEST(HevcSeekHeader, AStreamWithInBandParametersAtItsStartGetsNoneWithALaterIdr)
{
  Converter c;
  // the first packet: VPS/SPS/PPS and SEI in band, then the IDR; nothing added
  const Bytes first = c.Feed({vps, sps, pps, sei, idr});
  EXPECT_TRUE(Contains(first, sei) && Contains(first, idr));
  EXPECT_EQ(std::count(first.begin(), first.end(), 0x42), 1); // one SPS
  c.Feed({trail});
  // a later IDR, as a seek hands it over: no parameter sets in front of it
  const Bytes later = c.Feed({idr});
  EXPECT_TRUE(Contains(later, idr));
  EXPECT_FALSE(Contains(later, sps));
  EXPECT_FALSE(Contains(later, pps));
}

TEST(HevcSeekHeader, AFreshConverterPutsThemInFrontOfTheIdr)
{
  // a resume: the converter just opened, the stream entered at a later IDR
  Converter c;
  EXPECT_TRUE(ParamsBeforeIdr(c.Feed({idr})));
}

TEST(HevcSeekHeader, CAMLCodecResetPutsThemInFrontOfTheFirstPacket)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  ASSERT_FALSE(src.empty());
  // the reset arms them after writing the header on its own
  EXPECT_TRUE(std::regex_search(
      src, std::regex(R"(void CAMLCodec::Reset\(\)[\s\S]*?pre_header_feeding\(am_private, &am_private->am_pkt\);\s*hevc_header_with_first_packet\(am_private\);)")));
  // for HEVC, from the stream's own (Annex-B) extradata
  EXPECT_TRUE(std::regex_search(
      src, std::regex(R"(static void hevc_header_with_first_packet[\s\S]*?VFORMAT_HEVC[\s\S]*?memcpy\(para->hdr_buf\.data, para->extradata\.GetData\(\))")));
  // and AddData prepends hdr_buf to the first packet it writes
  EXPECT_TRUE(std::regex_search(
      src, std::regex(R"(const bool withExtradata = am_private->hdr_buf\.size > 0;[\s\S]*?memcpy\(pkt->data, am_private->hdr_buf\.data, am_private->hdr_buf\.size\);)")));
}

// libdovi, which the converter links against: no RPU passes through these tests
extern "C"
{
DoviRpuOpaque* dovi_parse_unspec62_nalu(const uint8_t*, size_t) { return nullptr; }
const DoviRpuDataHeader* dovi_rpu_get_header(const DoviRpuOpaque*) { return nullptr; }
int dovi_convert_rpu_with_mode(DoviRpuOpaque*, uint8_t) { return -1; }
int dovi_rpu_set_active_area_offsets(DoviRpuOpaque*, uint16_t, uint16_t, uint16_t, uint16_t) { return -1; }
const DoviData* dovi_write_unspec62_nalu(const DoviRpuOpaque*) { return nullptr; }
void dovi_data_free(const DoviData*) {}
void dovi_rpu_free_header(const DoviRpuDataHeader*) {}
void dovi_rpu_free(DoviRpuOpaque*) {}
}
