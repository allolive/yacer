/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A box asked to be the audio system (Kodi's Audio System, or Automatic with the eARC input on)
 *  on a bus where another device - an AVR or a soundbar on the TV - holds the audio system's
 *  logical address 5. The bus has one: libCEC's poll of 5 is acked, and before the fallback the
 *  allocation failed, the client never registered and the box had no CEC at all. It now
 *  registers as a recording device, with full CEC: the TV's remote reaches Kodi.
 */

#define YACER_CEC_DEFINE_FACTORY
#include "FakeAdapter.h"

#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

using namespace CEC;
using yacer_cec::CFakeBus;
using yacer_cec::Frame;

namespace
{
class LibcecAudioSystemTaken : public ::testing::Test
{
protected:
  void SetUp() override
  {
    CFakeBus::TvVendor() = CEC_VENDOR_LG;
    CFakeBus::OtherDevices() = {CECDEVICE_AUDIOSYSTEM}; // the AVR
  }

  void TearDown() override
  {
    if (HasFailure())
    {
      std::lock_guard<std::mutex> lock(m_lock);
      for (const std::string& line : m_log)
        printf("libcec: %s\n", line.c_str());
    }
    if (m_adapter)
    {
      m_adapter->Close();
      CECDestroy(m_adapter);
    }
    CFakeBus::OtherDevices().clear();
  }

  bool Open(cec_device_type type)
  {
    m_callbacks.Clear();
    m_callbacks.logMessage = &Log;
    m_callbacks.keyPress = &KeyPress;
    libcec_configuration config;
    config.Clear();
    snprintf(config.strDeviceName, sizeof(config.strDeviceName), "yacer");
    config.clientVersion = LIBCEC_VERSION_CURRENT;
    config.bActivateSource = 0;
    config.wakeDevices.Clear();
    config.powerOffDevices.Clear();
    config.deviceTypes.Add(type);
    config.callbacks = &m_callbacks;
    config.callbackParam = this;
    m_adapter = CECInitialise(&config);
    return m_adapter && m_adapter->Open("yacer-fake-bus", 5000);
  }

  bool Logged(const std::string& text)
  {
    std::lock_guard<std::mutex> lock(m_lock);
    for (const std::string& line : m_log)
      if (line.find(text) != std::string::npos)
        return true;
    return false;
  }

  std::vector<cec_user_control_code> Keys()
  {
    std::lock_guard<std::mutex> lock(m_lock);
    return m_keys;
  }

  static void Log(void* param, const cec_log_message* message)
  {
    auto* self = static_cast<LibcecAudioSystemTaken*>(param);
    std::lock_guard<std::mutex> lock(self->m_lock);
    self->m_log.emplace_back(message->message);
  }

  static void KeyPress(void* param, const cec_keypress* key)
  {
    auto* self = static_cast<LibcecAudioSystemTaken*>(param);
    std::lock_guard<std::mutex> lock(self->m_lock);
    self->m_keys.push_back(key->keycode);
  }

  ICECCallbacks m_callbacks;
  ICECAdapter* m_adapter = nullptr;
  std::mutex m_lock;
  std::vector<std::string> m_log;
  std::vector<cec_user_control_code> m_keys;
};
} // namespace

TEST_F(LibcecAudioSystemTaken, TheBoxRegistersAsARecordingDeviceWithFullCec)
{
  ASSERT_TRUE(Open(CEC_DEVICE_TYPE_AUDIO_SYSTEM)) << "the client did not register: no CEC";

  const cec_logical_addresses mine = m_adapter->GetLogicalAddresses();
  EXPECT_EQ(mine.primary, CECDEVICE_RECORDINGDEVICE1);
  EXPECT_FALSE(mine.IsSet(CECDEVICE_AUDIOSYSTEM)) << "the AVR's address";
  libcec_configuration config;
  config.Clear();
  ASSERT_TRUE(m_adapter->GetCurrentConfiguration(&config));
  EXPECT_EQ(config.deviceTypes[0], CEC_DEVICE_TYPE_RECORDING_DEVICE)
      << "Kodi reads the type it registered as back";
  EXPECT_TRUE(Logged("not the audio system: another device holds logical address 5"));

  // the TV's remote: Up pressed and released on the box's address
  CFakeBus* bus = CFakeBus::Current();
  const uint8_t toMe = static_cast<uint8_t>(mine.primary);
  bus->Receive(Frame({toMe, 0x44, CEC_USER_CONTROL_CODE_UP}));
  bus->Receive(Frame({toMe, 0x45}));
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (Keys().empty() && std::chrono::steady_clock::now() < end)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  ASSERT_FALSE(Keys().empty()) << "the TV's key did not reach the client";
  EXPECT_EQ(Keys().front(), CEC_USER_CONTROL_CODE_UP);
}

// Kodi sends its configuration again after any CEC setting change, its type still Audio System:
// the client keeps the type it registered as and its address, and reports them, rather than
// storing an audio system it does not hold
TEST_F(LibcecAudioSystemTaken, AnAudioSystemAskedAgainKeepsTheFallback)
{
  ASSERT_TRUE(Open(CEC_DEVICE_TYPE_AUDIO_SYSTEM));
  ASSERT_EQ(m_adapter->GetLogicalAddresses().primary, CECDEVICE_RECORDINGDEVICE1);

  libcec_configuration config;
  config.Clear();
  ASSERT_TRUE(m_adapter->GetCurrentConfiguration(&config));
  config.deviceTypes.Clear();
  config.deviceTypes.Add(CEC_DEVICE_TYPE_AUDIO_SYSTEM);
  config.callbacks = &m_callbacks;
  config.callbackParam = this;
  ASSERT_TRUE(m_adapter->SetConfiguration(&config));

  libcec_configuration now;
  now.Clear();
  ASSERT_TRUE(m_adapter->GetCurrentConfiguration(&now));
  EXPECT_EQ(now.deviceTypes[0], CEC_DEVICE_TYPE_RECORDING_DEVICE);
  EXPECT_FALSE(now.deviceTypes.IsSet(CEC_DEVICE_TYPE_AUDIO_SYSTEM));
  EXPECT_EQ(m_adapter->GetLogicalAddresses().primary, CECDEVICE_RECORDINGDEVICE1);
  EXPECT_FALSE(m_adapter->GetLogicalAddresses().IsSet(CECDEVICE_AUDIOSYSTEM));
}

// with address 5 free, the box is the audio system as before
TEST_F(LibcecAudioSystemTaken, WithFiveFreeTheBoxIsTheAudioSystem)
{
  CFakeBus::OtherDevices().clear();
  ASSERT_TRUE(Open(CEC_DEVICE_TYPE_AUDIO_SYSTEM));
  EXPECT_EQ(m_adapter->GetLogicalAddresses().primary, CECDEVICE_AUDIOSYSTEM);
  EXPECT_FALSE(Logged("not the audio system"));
}
