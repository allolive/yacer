/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The TV the user turned off stays off (34_07).
 *
 *  Replays what an LG TV sent the box on 2026-12-10, against the patched libCEC on a fake bus
 *  (FakeAdapter.h): a system audio mode request for 0.0.0.0 (05:70:00:00), a routing change to
 *  the box's address 2.0.0.0 (0f:80:00:00:20:00), then standby (0f:36). Before 34_07, libCEC
 *  made the box's audio system the active source on the routing change. An audio system cannot
 *  send Active Source, so the activation was retried every second, and every retry sent Image
 *  View On (50:04): the TV came back on after each standby.
 *
 *  The same scenarios run against a TV whose vendor has no handler of its own in libCEC (Vizio:
 *  the base CCECCommandHandler). There every retry of a source's activation sends Image View On
 *  (10:04) before Active Source, so a source - not only the audio system - powered the TV back
 *  on after its standby; with LG's handler a recording device's retries send Active Source only.
 *
 *  libCEC retries a pending activation every CEC_ACTIVE_SOURCE_SWITCH_RETRY_TIME_MS (1 s), so
 *  each quiet period below spans more than two retries: a retry that should not happen has two
 *  chances to show up in every window.
 */

#define YACER_CEC_DEFINE_FACTORY
#include "FakeAdapter.h"

#include "devices/CECBusDevice.h"
#include "implementations/CECCommandHandler.h"

#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

using namespace CEC;
using yacer_cec::CFakeBus;
using yacer_cec::Frame;

namespace
{
constexpr auto kQuiet = std::chrono::milliseconds(2 * CEC_ACTIVE_SOURCE_SWITCH_RETRY_TIME_MS + 600);
constexpr auto kDeadline = std::chrono::seconds(5);

bool WaitFor(const std::function<bool()>& condition)
{
  const auto end = std::chrono::steady_clock::now() + kDeadline;
  while (!condition())
  {
    if (std::chrono::steady_clock::now() > end)
      return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return true;
}

// the TV's vendor, and so its command handler in libCEC: LG's SimpLink, or the base handler
class LibcecTvStandby : public ::testing::TestWithParam<cec_vendor_id>
{
protected:
  void Open(cec_device_type type)
  {
    CFakeBus::TvVendor() = GetParam();
    m_callbacks.Clear();
    m_callbacks.logMessage = &Log;
    libcec_configuration config;
    config.Clear();
    snprintf(config.strDeviceName, sizeof(config.strDeviceName), "yacer");
    config.clientVersion = LIBCEC_VERSION_CURRENT;
    // Kodi's settings on the box: no "power on TV when activating", no devices to wake
    config.bActivateSource = 0;
    config.wakeDevices.Clear();
    config.powerOffDevices.Clear();
    config.deviceTypes.Add(type);
    config.callbacks = &m_callbacks;
    config.callbackParam = this;
    m_adapter = CECInitialise(&config);
    ASSERT_NE(m_adapter, nullptr);
    ASSERT_TRUE(m_adapter->Open("yacer-fake-bus", 5000));
    m_bus = CFakeBus::Current();
    m_processor = static_cast<CLibCEC*>(m_adapter)->m_cec;
    m_me = m_adapter->GetLogicalAddresses().primary;
    // the TV's handler is its vendor's once its vendor id is known (LG's SimpLink on the box)
    ASSERT_TRUE(WaitFor([this] {
      return m_processor->GetDevice(CECDEVICE_TV)->GetCurrentVendorId() == GetParam();
    }));
  }

  void TearDown() override
  {
    if (HasFailure())
    {
      std::lock_guard<std::mutex> lock(m_logLock);
      for (const std::string& line : m_log)
        printf("libcec: %s\n", line.c_str());
    }
    if (m_adapter)
    {
      m_adapter->Close();
      CECDestroy(m_adapter);
    }
  }

  // the TV broadcasts standby; returns how many frames libCEC had sent once it took it in
  size_t TvStandby()
  {
    m_bus->Receive(Frame({0x0f, 0x36}));
    // libCEC handles received frames and its pending activations on one thread, so once the TV
    // reads standby, every frame sent from here on was sent after the standby was handled
    EXPECT_TRUE(WaitFor([this] {
      return m_processor->GetDevice(CECDEVICE_TV)->GetCurrentPowerStatus() ==
             CEC_POWER_STATUS_STANDBY;
    }));
    return m_bus->Sent().size();
  }

  bool ActivationPending()
  {
    CCECBusDevice* device = m_processor->GetDevice(m_me);
    const bool pending = device->GetHandler()->ActiveSourcePending();
    device->MarkHandlerReady();
    return pending;
  }

  // frames the box sent with this opcode, from index `from` on
  std::vector<std::string> SentByMe(cec_opcode opcode, size_t from = 0)
  {
    std::vector<std::string> found;
    const std::vector<cec_command> sent = m_bus->Sent();
    for (size_t i = from; i < sent.size(); i++)
      if (sent[i].initiator == m_me && sent[i].opcode_set && sent[i].opcode == opcode)
        found.push_back(yacer_cec::Hex(sent[i]));
    return found;
  }

  static void Log(void* param, const cec_log_message* message)
  {
    auto* self = static_cast<LibcecTvStandby*>(param);
    std::lock_guard<std::mutex> lock(self->m_logLock);
    self->m_log.emplace_back(message->message);
  }

  ICECCallbacks m_callbacks;
  ICECAdapter* m_adapter = nullptr;
  CFakeBus* m_bus = nullptr;
  CCECProcessor* m_processor = nullptr;
  cec_logical_address m_me = CECDEVICE_UNKNOWN;
  std::mutex m_logLock;
  std::vector<std::string> m_log;
};

} // namespace

// The box as the TV's sound system (Kodi's CEC device type Audio System, or Automatic with the
// eARC input on): the TV routing to the box never makes libCEC power the TV on, before or after
// the standby, and nothing is left to retry.
TEST_P(LibcecTvStandby, AnAudioSystemNeverPowersTheTvOn)
{
  ASSERT_NO_FATAL_FAILURE(Open(CEC_DEVICE_TYPE_AUDIO_SYSTEM));
  ASSERT_EQ(m_me, CECDEVICE_AUDIOSYSTEM);

  m_bus->Receive(Frame({0x05, 0x70, 0x00, 0x00})); // system audio mode request, 0.0.0.0
  m_bus->Receive(Frame({0x0f, 0x80, 0x00, 0x00, 0x20, 0x00})); // routing change to 2.0.0.0
  std::this_thread::sleep_for(kQuiet);
  EXPECT_FALSE(m_processor->GetDevice(m_me)->IsActiveSource())
      << "the audio system was made the active source";

  const size_t standby = TvStandby();
  std::this_thread::sleep_for(kQuiet);

  EXPECT_EQ(SentByMe(CEC_OPCODE_IMAGE_VIEW_ON), std::vector<std::string>{})
      << "the audio system sent Image View On";
  EXPECT_FALSE(ActivationPending()) << "an activation is still pending after the TV's standby";

  // On an LG TV the standby leaves the box's own power status 'in transition' (the LG handler's
  // state reset). The one place it reaches the bus is the answer to the TV's power question, which
  // must still be 'on': a TV told its sound system is not on drops it.
  m_bus->Receive(Frame({0x05, 0x8f}));
  ASSERT_TRUE(WaitFor([&] { return !SentByMe(CEC_OPCODE_REPORT_POWER_STATUS, standby).empty(); }));
  EXPECT_EQ(SentByMe(CEC_OPCODE_REPORT_POWER_STATUS, standby).front(), "50:90:00");
}

// Any source: an activation the bus refused is retried, each retry powering the TV on. The TV's
// standby ends it.
TEST_P(LibcecTvStandby, TheTvsStandbyEndsAPendingActivation)
{
  ASSERT_NO_FATAL_FAILURE(Open(CEC_DEVICE_TYPE_RECORDING_DEVICE));
  ASSERT_EQ(m_me, CECDEVICE_RECORDINGDEVICE1);

  m_bus->RefuseActiveSource(true);
  m_bus->Receive(Frame({0x0f, 0x80, 0x00, 0x00, 0x20, 0x00})); // routing change to 2.0.0.0
  // the precondition: the activation failed and waits for its retry
  ASSERT_TRUE(WaitFor([this] { return ActivationPending(); }));

  const size_t standby = TvStandby();
  std::this_thread::sleep_for(kQuiet);

  EXPECT_EQ(SentByMe(CEC_OPCODE_IMAGE_VIEW_ON, standby), std::vector<std::string>{})
      << "Image View On after the TV's standby";
  EXPECT_EQ(SentByMe(CEC_OPCODE_ACTIVE_SOURCE, standby), std::vector<std::string>{})
      << "Active Source retried after the TV's standby";
  EXPECT_FALSE(ActivationPending()) << "an activation is still pending after the TV's standby";
}

// Any source: an activation that fails while the TV is in standby arms no retry. This closes a
// race the TV's standby leaves open: Kodi's own activation (the CEC adapter's SetActiveSource, on
// Kodi's thread) sends Image View On and Active Source, the TV's standby is handled on libCEC's
// thread, and its cancellation of pending activations can run before the failed activation arms
// its retry - which then outlives the standby, each retry powering the TV back on.
//
// The bus cannot force that order (the cancellation waits for the frame in flight, then races
// the arming). What closes it is the TV's power status, which the standby sets before it cancels
// and which the arming reads under the lock the cancellation takes. The test puts the TV in
// standby while the activation's Active Source is in flight - by the TV's report of its power
// status, which cancels nothing - so only that check stands between the failure and a retry.
class LibcecTvStandbyRace : public LibcecTvStandby
{
};

TEST_P(LibcecTvStandbyRace, AnActivationFailingWithTheTvInStandbyIsNotRetried)
{
  ASSERT_NO_FATAL_FAILURE(Open(CEC_DEVICE_TYPE_RECORDING_DEVICE));
  ASSERT_EQ(m_me, CECDEVICE_RECORDINGDEVICE1);

  m_bus->RefuseActiveSource(true);
  bool tvInStandby = false;
  m_bus->OnActiveSource([&] {
    m_bus->OnActiveSource(nullptr);
    m_bus->Receive(Frame({static_cast<uint8_t>(m_me), 0x90, 0x01})); // TV: power status standby
    tvInStandby = WaitFor([this] {
      return m_processor->GetDevice(CECDEVICE_TV)->GetCurrentPowerStatus() ==
             CEC_POWER_STATUS_STANDBY;
    });
  });
  EXPECT_FALSE(m_adapter->SetActiveSource()) << "the bus refused the Active Source";
  ASSERT_TRUE(tvInStandby) << "the TV's report was not handled while Active Source was sent";
  const size_t failed = m_bus->Sent().size();
  std::this_thread::sleep_for(kQuiet);

  EXPECT_EQ(SentByMe(CEC_OPCODE_IMAGE_VIEW_ON, failed), std::vector<std::string>{})
      << "Image View On retried with the TV in standby";
  EXPECT_EQ(SentByMe(CEC_OPCODE_ACTIVE_SOURCE, failed), std::vector<std::string>{})
      << "Active Source retried with the TV in standby";
  EXPECT_FALSE(ActivationPending()) << "an activation is pending with the TV in standby";
}

std::string TvName(const ::testing::TestParamInfo<cec_vendor_id>& info)
{
  return info.param == CEC_VENDOR_LG ? "Lg" : "Generic";
}

INSTANTIATE_TEST_SUITE_P(Tv, LibcecTvStandby, ::testing::Values(CEC_VENDOR_LG, CEC_VENDOR_VIZIO), TvName);
INSTANTIATE_TEST_SUITE_P(Tv, LibcecTvStandbyRace, ::testing::Values(CEC_VENDOR_LG, CEC_VENDOR_VIZIO), TvName);
