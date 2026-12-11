/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The CEC bus, for host tests of the patched libCEC: the one thing a test stands in for.
 *
 *  libCEC talks to hardware through IAdapterCommunication, which CAdapterFactory::GetInstance
 *  creates. The suite compiles every libCEC translation unit it needs except AdapterFactory.cpp
 *  and the adapters themselves, and this header defines the factory, so libCEC opens this bus
 *  instead of a device. Everything above the adapter - processor, client, devices, command
 *  handlers - is the shipped code.
 *
 *  The bus holds one other device, a TV at 0.0.0.0 and logical address 0, and the box at physical
 *  address 2.0.0.0. The TV is an LG (vendor 00e091, libCEC's SimpLink handler) unless the test
 *  names another vendor before opening (TvVendor()). The TV acks what is sent to it and answers
 *  what libCEC asks it on registration (vendor id, power status, physical address, CEC version,
 *  OSD name); every other address nacks, so libCEC claims the first address of its device type,
 *  unless the test puts another device on the bus before opening (OtherDevices(): it acks its
 *  polls and what is sent to it, and answers nothing).
 *  Every frame libCEC transmits is recorded, in order. A test plays the TV's side with Receive().
 */

#pragma once

#include "LibCEC.h"
#include "CECProcessor.h"
#include "adapter/AdapterCommunication.h"
#include "adapter/AdapterFactory.h"

#include <cstdio>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <string>
#include <vector>

namespace yacer_cec
{
using namespace CEC;

// a frame as the CEC log writes it: header byte (initiator, destination), opcode, operands
inline cec_command Frame(std::initializer_list<uint8_t> bytes)
{
  cec_command c;
  c.Clear();
  auto it = bytes.begin();
  c.initiator = static_cast<cec_logical_address>(*it >> 4);
  c.destination = static_cast<cec_logical_address>(*it & 0xF);
  if (++it != bytes.end())
  {
    c.opcode = static_cast<cec_opcode>(*it);
    c.opcode_set = 1;
    ++it;
  }
  for (; it != bytes.end(); ++it)
    c.parameters.PushBack(*it);
  return c;
}

inline std::string Hex(const cec_command& c)
{
  char buf[8];
  snprintf(buf, sizeof(buf), "%x%x", c.initiator, c.destination);
  std::string s(buf);
  if (c.opcode_set)
  {
    snprintf(buf, sizeof(buf), ":%02x", c.opcode);
    s += buf;
  }
  for (uint8_t i = 0; i < c.parameters.size; i++)
  {
    snprintf(buf, sizeof(buf), ":%02x", c.parameters[i]);
    s += buf;
  }
  return s;
}

class CFakeBus : public IAdapterCommunication
{
public:
  explicit CFakeBus(IAdapterCommunicationCallback* callback) : IAdapterCommunication(callback) {}

  // the bus libCEC opened last (one per test process)
  static CFakeBus*& Current()
  {
    static CFakeBus* bus = nullptr;
    return bus;
  }

  // the vendor the TV reports, read when libCEC asks it: set before the bus is opened
  static cec_vendor_id& TvVendor()
  {
    static cec_vendor_id vendor = CEC_VENDOR_LG;
    return vendor;
  }

  // other devices on the bus, set before it is opened: an AVR at 5 holds the audio system address
  static std::vector<cec_logical_address>& OtherDevices()
  {
    static std::vector<cec_logical_address> devices;
    return devices;
  }

  static bool IsOtherDevice(cec_logical_address address)
  {
    for (cec_logical_address device : OtherDevices())
      if (device == address)
        return true;
    return false;
  }

  // the TV sends a frame; libCEC's processor thread handles it
  void Receive(const cec_command& c) { m_callback->OnCommandReceived(c); }

  // the TV refuses (nacks) the Active Source broadcast: a source's activation then fails and
  // stays pending, as it does on a bus that drops the frame
  void RefuseActiveSource(bool refuse)
  {
    std::lock_guard<std::mutex> lock(m_lock);
    m_refuseActiveSource = refuse;
  }

  // called on the transmitting thread for every Active Source the box sends, before the bus
  // answers it: lets a test put a frame from the TV between the send and its outcome
  void OnActiveSource(std::function<void()> hook)
  {
    std::lock_guard<std::mutex> lock(m_lock);
    m_onActiveSource = std::move(hook);
  }

  std::vector<cec_command> Sent()
  {
    std::lock_guard<std::mutex> lock(m_lock);
    return m_sent;
  }

  cec_adapter_message_state Write(const cec_command& data, bool& bRetry, uint8_t, bool) override
  {
    bRetry = false;
    bool refuseActiveSource;
    std::function<void()> onActiveSource;
    {
      std::lock_guard<std::mutex> lock(m_lock);
      m_sent.push_back(data);
      refuseActiveSource = m_refuseActiveSource;
      if (data.opcode_set && data.opcode == CEC_OPCODE_ACTIVE_SOURCE)
        onActiveSource = m_onActiveSource;
    }
    if (onActiveSource)
      onActiveSource();
    if (!data.opcode_set) // a poll: the TV and the other devices are there
      return data.destination == CECDEVICE_TV || IsOtherDevice(data.destination)
                 ? ADAPTER_MESSAGE_STATE_SENT_ACKED
                 : ADAPTER_MESSAGE_STATE_SENT_NOT_ACKED;
    if (refuseActiveSource && data.opcode == CEC_OPCODE_ACTIVE_SOURCE)
      return ADAPTER_MESSAGE_STATE_SENT_NOT_ACKED;
    if (data.destination == CECDEVICE_BROADCAST || IsOtherDevice(data.destination))
      return ADAPTER_MESSAGE_STATE_SENT_ACKED;
    if (data.destination != CECDEVICE_TV)
      return ADAPTER_MESSAGE_STATE_SENT_NOT_ACKED;

    const uint8_t reply = static_cast<uint8_t>(data.initiator); // TV (0) -> the asker
    switch (data.opcode)
    {
      case CEC_OPCODE_GIVE_DEVICE_VENDOR_ID:
      {
        const uint32_t vendor = TvVendor();
        Receive(Frame({0x0f, 0x87, static_cast<uint8_t>(vendor >> 16),
                       static_cast<uint8_t>(vendor >> 8), static_cast<uint8_t>(vendor)}));
      }
        break;
      case CEC_OPCODE_GIVE_DEVICE_POWER_STATUS:
        Receive(Frame({reply, 0x90, 0x00}));
        break;
      case CEC_OPCODE_GIVE_PHYSICAL_ADDRESS:
        Receive(Frame({0x0f, 0x84, 0x00, 0x00, 0x00}));
        break;
      case CEC_OPCODE_GET_CEC_VERSION:
        Receive(Frame({reply, 0x9e, 0x05}));
        break;
      case CEC_OPCODE_GIVE_OSD_NAME:
        Receive(Frame({reply, 0x47, 'T', 'V'}));
        break;
      default:
        break;
    }
    return ADAPTER_MESSAGE_STATE_SENT_ACKED;
  }

  bool Open(uint32_t, bool, bool) override { return m_open = true; }
  void Close(void) override { m_open = false; }
  bool IsOpen(void) override { return m_open; }
  bool SetLineTimeout(uint8_t) override { return true; }
  bool StartBootloader(void) override { return false; }
  bool SetLogicalAddresses(const cec_logical_addresses& addresses) override
  {
    m_addresses = addresses;
    return true;
  }
  cec_logical_addresses GetLogicalAddresses(void) const override { return m_addresses; }
  bool PingAdapter(void) override { return true; }
  uint16_t GetFirmwareVersion(void) override { return 1; }
  uint32_t GetFirmwareBuildDate(void) override { return 0; }
  bool IsRunningLatestFirmware(void) override { return true; }
  bool SetControlledMode(bool) override { return true; }
  bool SaveConfiguration(const libcec_configuration&) override { return false; }
  bool SetAutoMode(bool) override { return false; }
  bool GetConfiguration(libcec_configuration&) override { return false; }
  std::string GetPortName(void) override { return "yacer-fake-bus"; }
  uint16_t GetPhysicalAddress(void) override { return 0x2000; }
  cec_vendor_id GetVendorId(void) override { return CEC_VENDOR_UNKNOWN; }
  bool SupportsSourceLogicalAddress(const cec_logical_address) override { return true; }
  cec_adapter_type GetAdapterType(void) override { return ADAPTERTYPE_AOCEC; } // the box's
  uint16_t GetAdapterVendorId(void) const override { return 0; }
  uint16_t GetAdapterProductId(void) const override { return 0; }
  void SetActiveSource(bool, bool) override {}
#if CEC_LIB_VERSION_MAJOR >= 5
  bool GetStats(struct cec_adapter_stats*) override { return false; }
#endif

private:
  std::mutex m_lock;
  std::vector<cec_command> m_sent;
  bool m_refuseActiveSource = false;
  std::function<void()> m_onActiveSource;
  bool m_open = false;
  cec_logical_addresses m_addresses;
};
} // namespace yacer_cec

// The factory libCEC calls to open its adapter. Defined in exactly one translation unit of the
// test (YACER_CEC_DEFINE_FACTORY), in place of adapter/AdapterFactory.cpp, which is not compiled.
#ifdef YACER_CEC_DEFINE_FACTORY
namespace CEC
{
int8_t CAdapterFactory::FindAdapters(cec_adapter*, uint8_t, const char*) { return 0; }
int8_t CAdapterFactory::DetectAdapters(cec_adapter_descriptor*, uint8_t, const char*) { return 0; }
void CAdapterFactory::InitVideoStandalone(void) {}
IAdapterCommunication* CAdapterFactory::GetInstance(const char*, uint16_t)
{
  yacer_cec::CFakeBus::Current() = new yacer_cec::CFakeBus(m_lib->m_cec);
  return yacer_cec::CFakeBus::Current();
}
} // namespace CEC
#endif
