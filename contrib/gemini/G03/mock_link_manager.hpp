#ifndef G03_MOCK_LINK_MANAGER_HPP
#define G03_MOCK_LINK_MANAGER_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "master_board_sdk/Link_manager.h"

namespace g03 {

struct CapturedFrame {
  std::vector<uint8_t> payload;
  std::vector<uint8_t> wire_eth_frame;
  std::string interface_name;
};

class VirtualTransportHub {
 public:
  static VirtualTransportHub& Instance();

  void Reset();

  void RegisterLink(LINK_manager* link);
  void UnregisterLink(LINK_manager* link);
  void OnStart(LINK_manager* link, const std::string& if_name);
  void OnStop(LINK_manager* link);
  void OnSetCallback(LINK_manager* link, LINK_manager_callback* cb);
  int OnSend(LINK_manager* link, const uint8_t* payload, int len);

  // Injects a payload framed through upstream ETHERNET_packet::toBytes() and
  // parsed back through get_src_mac_FromRaw / get_payload_len_FromRaw /
  // get_payload_FromRaw, then dispatches to MasterBoardInterface::callback().
  void InjectEthernetPayload(const uint8_t src_mac[6], const uint8_t* payload, int len);

  // Injects a raw payload directly to MasterBoardInterface::callback() (used
  // for malformed-length tests without bypassing normal-length framing tests).
  void InjectRawPayload(const uint8_t src_mac[6], const uint8_t* data, int len);

  const std::vector<CapturedFrame>& SentFrames() const { return sent_frames_; }
  void ClearSentFrames() { sent_frames_.clear(); }

  int StartCount() const { return start_count_; }
  int StopCount() const { return stop_count_; }
  bool IsStarted() const { return is_started_; }
  const std::string& LastInterface() const { return last_interface_; }

 private:
  VirtualTransportHub() = default;

  LINK_manager* active_link_ = nullptr;
  LINK_manager_callback* active_callback_ = nullptr;
  std::vector<CapturedFrame> sent_frames_;
  int start_count_ = 0;
  int stop_count_ = 0;
  bool is_started_ = false;
  std::string last_interface_;
};

}  // namespace g03

#endif  // G03_MOCK_LINK_MANAGER_HPP
