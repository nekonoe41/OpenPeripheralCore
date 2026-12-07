#include "mock_link_manager.hpp"

#include <cstring>
#include <stdexcept>

#include "master_board_sdk/ESPNOW_manager.h"
#include "master_board_sdk/ETHERNET_types.h"

namespace g03 {

VirtualTransportHub& VirtualTransportHub::Instance() {
  static VirtualTransportHub hub;
  return hub;
}

void VirtualTransportHub::Reset() {
  active_link_ = nullptr;
  active_callback_ = nullptr;
  sent_frames_.clear();
  start_count_ = 0;
  stop_count_ = 0;
  is_started_ = false;
  last_interface_.clear();
}

void VirtualTransportHub::RegisterLink(LINK_manager* link) {
  active_link_ = link;
}

void VirtualTransportHub::UnregisterLink(LINK_manager* link) {
  if (active_link_ == link) {
    active_link_ = nullptr;
    active_callback_ = nullptr;
    is_started_ = false;
  }
}

void VirtualTransportHub::OnStart(LINK_manager* link, const std::string& if_name) {
  active_link_ = link;
  last_interface_ = if_name;
  is_started_ = true;
  ++start_count_;
}

void VirtualTransportHub::OnStop(LINK_manager* link) {
  if (active_link_ == link) {
    is_started_ = false;
  }
  ++stop_count_;
}

void VirtualTransportHub::OnSetCallback(LINK_manager* link, LINK_manager_callback* cb) {
  active_link_ = link;
  active_callback_ = cb;
}

int VirtualTransportHub::OnSend(LINK_manager* link, const uint8_t* payload, int len) {
  if (!is_started_ || link == nullptr || link->mypacket == nullptr) {
    return -1;
  }
  if (len < 0 || len > 255) {
    return -1;
  }

  // Exercise the real upstream Packet_t serialization (no packet shrinking).
  uint8_t* pkt_payload = link->mypacket->get_payload_ptr();
  if (pkt_payload != nullptr && len > 0) {
    std::memcpy(pkt_payload, payload, static_cast<size_t>(len));
  }
  link->mypacket->set_payload_len(len);

  uint8_t raw_wire[LEN_RAWBYTES_MAX];
  std::memset(raw_wire, 0, sizeof(raw_wire));
  int wire_len = link->mypacket->toBytes(raw_wire, LEN_RAWBYTES_MAX);

  CapturedFrame frame;
  frame.payload.assign(payload, payload + len);
  frame.wire_eth_frame.assign(raw_wire, raw_wire + wire_len);
  frame.interface_name = last_interface_;
  sent_frames_.push_back(std::move(frame));
  return len;
}

void VirtualTransportHub::InjectEthernetPayload(const uint8_t src_mac[6],
                                                const uint8_t* payload,
                                                int len) {
  if (active_callback_ == nullptr) {
    throw std::runtime_error("VirtualTransportHub: no active callback registered");
  }

  ETHERNET_packet eth_pkt;
  uint8_t dst_mac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  eth_pkt.set_src_mac(const_cast<uint8_t*>(src_mac));
  eth_pkt.set_dst_mac(dst_mac);
  if (len > 0) {
    std::memcpy(eth_pkt.get_payload_ptr(), payload, static_cast<size_t>(len));
  }
  eth_pkt.set_payload_len(len);

  uint8_t wire[LEN_RAWBYTES_MAX];
  std::memset(wire, 0, sizeof(wire));
  int wire_len = eth_pkt.toBytes(wire, LEN_RAWBYTES_MAX);

  uint8_t* decoded_mac = eth_pkt.get_src_mac_FromRaw(wire, wire_len);
  int decoded_len = eth_pkt.get_payload_len_FromRaw(wire, wire_len);
  uint8_t* decoded_payload = eth_pkt.get_payload_FromRaw(wire, wire_len);

  active_callback_->callback(decoded_mac, decoded_payload, decoded_len);
}

void VirtualTransportHub::InjectRawPayload(const uint8_t src_mac[6],
                                           const uint8_t* data,
                                           int len) {
  if (active_callback_ == nullptr) {
    throw std::runtime_error("VirtualTransportHub: no active callback registered");
  }
  uint8_t mac_copy[6];
  std::memcpy(mac_copy, src_mac, 6);
  std::vector<uint8_t> buf(data, data + len);
  active_callback_->callback(mac_copy, buf.data(), len);
}

}  // namespace g03

// ---- Offline LINK_manager implementation (zero sockets, zero NIC ops) ----

LINK_manager::~LINK_manager() {
  g03::VirtualTransportHub::Instance().UnregisterLink(this);
}

void LINK_manager::set_interface(const std::string& interface_name) {
  this->interface = interface_name;
  g03::VirtualTransportHub::Instance().RegisterLink(this);
}

void LINK_manager::set_src_mac(uint8_t src_mac[6]) {
  if (mypacket != nullptr) {
    mypacket->set_src_mac(src_mac);
  }
}

void LINK_manager::set_dst_mac(uint8_t dst_mac[6]) {
  if (mypacket != nullptr) {
    mypacket->set_dst_mac(dst_mac);
  }
}

void LINK_manager::set_recv_callback(LINK_manager_callback* obj_link_manager_callback) {
  recv_thread_params.obj_link_manager_callback = obj_link_manager_callback;
  g03::VirtualTransportHub::Instance().OnSetCallback(this, obj_link_manager_callback);
}

void LINK_manager::start() {
  g03::VirtualTransportHub::Instance().OnStart(this, this->interface);
}

void LINK_manager::stop() {
  g03::VirtualTransportHub::Instance().OnStop(this);
}

void LINK_manager::end() {
  stop();
}

int LINK_manager::send(uint8_t* payload, int len) {
  return g03::VirtualTransportHub::Instance().OnSend(this, payload, len);
}

int LINK_manager::send() {
  if (mypacket == nullptr) {
    return -1;
  }
  return g03::VirtualTransportHub::Instance().OnSend(
      this, mypacket->get_payload_ptr(), mypacket->get_payload_len());
}

void* LINK_manager::sock_recv_thread(void* /*p_arg*/) {
  return nullptr;
}

// ---- Offline ESPNOW_manager stubs (linked by master_board_interface.cpp) ----

ESPNOW_manager::~ESPNOW_manager() = default;

void ESPNOW_manager::set_filter(uint8_t* /*src_mac*/, uint8_t* /*dst_mac*/) {}

void ESPNOW_manager::unset_filter() {}

void ESPNOW_manager::bind_filter() {}

void ESPNOW_manager::stop() {
  LINK_manager::stop();
}
