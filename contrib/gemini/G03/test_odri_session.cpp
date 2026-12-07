#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "master_board_sdk/ETHERNET_types.h"
#include "master_board_sdk/defines.h"
#include "master_board_sdk/master_board_interface.h"
#include "master_board_sdk/protocol.h"
#include "mock_link_manager.hpp"

namespace {

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const char* category, const char* test_id, const std::string& desc) {
  if (cond) {
    ++g_pass;
    std::cout << "[PASS][" << category << "][" << test_id << "] " << desc << "\n";
  } else {
    ++g_fail;
    std::cerr << "[FAIL][" << category << "][" << test_id << "] " << desc << "\n";
  }
}

constexpr uint8_t kBoardMac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x42};

ack_packet_t MakeAck(uint16_t proto_ver, uint16_t session_id, uint8_t spi_connected) {
  ack_packet_t ack{};
  ack.protocol_version = proto_ver;
  ack.session_id = session_id;
  ack.spi_connected = spi_connected;
  return ack;
}

sensor_packet_t MakeSensor(uint16_t session_id,
                           uint16_t sensor_index,
                           uint16_t packet_loss,
                           uint16_t last_cmd_index) {
  sensor_packet_t pkt{};
  std::memset(&pkt, 0, sizeof(pkt));
  pkt.session_id = session_id;
  pkt.sensor_index = sensor_index;
  pkt.packet_loss = packet_loss;
  pkt.last_cmd_index = last_cmd_index;
  return pkt;
}

void InjectAck(const ack_packet_t& ack) {
  g03::VirtualTransportHub::Instance().InjectEthernetPayload(
      kBoardMac, reinterpret_cast<const uint8_t*>(&ack), static_cast<int>(sizeof(ack_packet_t)));
}

void InjectSensor(const sensor_packet_t& pkt) {
  g03::VirtualTransportHub::Instance().InjectEthernetPayload(
      kBoardMac, reinterpret_cast<const uint8_t*>(&pkt), static_cast<int>(sizeof(sensor_packet_t)));
}

void EstablishSession(MasterBoardInterface& iface, uint8_t spi_mask, uint16_t& out_sid) {
  auto& hub = g03::VirtualTransportHub::Instance();
  hub.Reset();
  int rc_init = iface.Init();
  if (rc_init != 0) {
    throw std::runtime_error("EstablishSession: Init() failed");
  }
  out_sid = static_cast<uint16_t>(iface.GetSessionId());
  int rc_send = iface.SendInit();
  if (rc_send != 0) {
    throw std::runtime_error("EstablishSession: SendInit() failed");
  }
  InjectAck(MakeAck(PROTOCOL_VERSION, out_sid, spi_mask));
}

// ---------------------------------------------------------------------------
// T01: Upstream protocol constants & full packet sizes (no packet shrinking)
// ---------------------------------------------------------------------------
void Test01_ProtocolConstantsAndWireSizes() {
  std::cout << "\n=== T01: Protocol Constants & Full Wire Packet Sizes ===\n";
  Check(PROTOCOL_VERSION == 4, "SPEC", "T01.1", "PROTOCOL_VERSION == 4");
  Check(N_SLAVES == 6, "SPEC", "T01.2", "N_SLAVES == 6");
  Check(MAX_HIST == 20, "SPEC", "T01.3", "MAX_HIST == 20");
  Check(sizeof(init_packet_t) == 4, "SPEC", "T01.4", "sizeof(init_packet_t) == 4 bytes");
  Check(sizeof(ack_packet_t) == 5, "SPEC", "T01.5", "sizeof(ack_packet_t) == 5 bytes");
  Check(sizeof(command_packet_t) == 172, "SPEC", "T01.6", "sizeof(command_packet_t) == 172 bytes");
  Check(sizeof(powerboard_packet_t) == 8, "OBS", "T01.7a",
        "sizeof(powerboard_packet_t) == 8 bytes (doc claims 12 bytes)");
  Check(sizeof(sensor_packet_t) == 208, "OBS", "T01.7b",
        "sizeof(sensor_packet_t) == 208 bytes (header/fw=208B vs doc=212B discrepancy)");
  Check(ETH_SEND_SIZE_MIN == 64 && ETH_RECV_SIZE_MIN == 16, "SPEC", "T01.8",
        "ETH_SEND_SIZE_MIN == 64, ETH_RECV_SIZE_MIN == 16");

  ETHERNET_data eth_hdr;
  Check(eth_hdr.ethertype == 0xb588, "SPEC", "T01.9",
        "ETHERNET_data default ethertype == 0xb588 (wire 0x88b5)");
}

// ---------------------------------------------------------------------------
// T02: Initialization & interface prefix routing
// ---------------------------------------------------------------------------
void Test02_InitAndInterfaceRouting() {
  std::cout << "\n=== T02: Initialization & Interface Prefix Routing ===\n";
  auto& hub = g03::VirtualTransportHub::Instance();

  {
    hub.Reset();
    MasterBoardInterface bad_if("lo0");
    int rc = bad_if.Init();
    Check(rc == -1, "OBS", "T02.1", "Init() rejects non-'e'/'w' interface ('lo0') with -1");
    Check(hub.StartCount() == 0, "OBS", "T02.2", "Rejected interface does not start link_handler");
  }

  {
    hub.Reset();
    MasterBoardInterface eth_if("eth_mock0");
    int rc = eth_if.Init();
    Check(rc == 0, "SPEC", "T02.3", "Init() succeeds on Ethernet prefix ('eth_mock0')");
    Check(hub.StartCount() == 1 && hub.IsStarted() && hub.LastInterface() == "eth_mock0",
          "OBS", "T02.4", "Ethernet link_handler started on 'eth_mock0'");
    Check(!eth_if.IsAckMsgReceived() && !eth_if.IsTimeout(), "SPEC", "T02.5",
          "Post-Init state: IsAckMsgReceived()==false, IsTimeout()==false");
    Check(eth_if.GetProtocolVersion() == 4, "SPEC", "T02.6", "GetProtocolVersion() == 4");
    int sid = eth_if.GetSessionId();
    Check(sid >= 0 && sid <= 65535, "OBS", "T02.7",
          "Normal-mode Init() generates uint16 session_id=" + std::to_string(sid) +
              " (note: upstream does not exclude reserved 0)");
    eth_if.Stop();
    Check(hub.StopCount() == 1 && !hub.IsStarted(), "OBS", "T02.8", "Stop() stops link_handler");
  }

  {
    hub.Reset();
    MasterBoardInterface wifi_if("wlan_mock0");
    int rc = wifi_if.Init();
    Check(rc == 0 && hub.StartCount() == 1 && hub.LastInterface() == "wlan_mock0",
          "OBS", "T02.9", "Init() succeeds on WiFi prefix ('wlan_mock0') via ESPNOW stub");
    wifi_if.Stop();
  }
}

// ---------------------------------------------------------------------------
// T03: Pre-handshake gating & protocol version verification
// ---------------------------------------------------------------------------
void Test03_PreHandshakeAndProtocolVersion() {
  std::cout << "\n=== T03: Pre-Handshake Gating & Protocol Version Verification ===\n";
  auto& hub = g03::VirtualTransportHub::Instance();
  hub.Reset();

  MasterBoardInterface iface("eth_mock0");
  Check(iface.Init() == 0, "SPEC", "T03.1", "Init() returns 0");
  const uint16_t sid = static_cast<uint16_t>(iface.GetSessionId());

  // ACK before SendInit() must be ignored (init_sent == false).
  InjectAck(MakeAck(PROTOCOL_VERSION, sid, 0x3F));
  Check(!iface.IsAckMsgReceived(), "OBS", "T03.2",
        "ACK received before SendInit() is ignored (init_sent==false)");

  // Sensor packet before ACK must be ignored (ack_received == false).
  InjectSensor(MakeSensor(sid, 0, 0, 0));
  Check(iface.GetSensorsSent() == 0, "OBS", "T03.3",
        "Sensor packet received before ACK is ignored");

  // SendInit() transmits full 4-byte init_packet_t inside 64-byte padded Ethernet frame.
  Check(iface.SendInit() == 0, "SPEC", "T03.4", "SendInit() returns 0");
  Check(hub.SentFrames().size() == 1, "OBS", "T03.5", "SendInit() emitted 1 frame");
  const auto& init_frame = hub.SentFrames().back();
  Check(init_frame.payload.size() == sizeof(init_packet_t), "SPEC", "T03.6",
        "Init payload size == 4 bytes (no shrinking)");
  Check(init_frame.wire_eth_frame.size() == ETH_SEND_SIZE_MIN, "SPEC", "T03.7",
        "Init Ethernet wire frame padded to ETH_SEND_SIZE_MIN (64 bytes)");
  init_packet_t sent_init{};
  std::memcpy(&sent_init, init_frame.payload.data(), sizeof(init_packet_t));
  Check(sent_init.protocol_version == PROTOCOL_VERSION && sent_init.session_id == sid,
        "SPEC", "T03.8", "Init payload carries protocol_version=4 and matching session_id");

  // Malformed payload lengths are silently ignored.
  const uint8_t junk3[3] = {0x04, 0x00, 0x01};
  const uint8_t junk6[6] = {0x04, 0x00, 0x01, 0x02, 0x03, 0x04};
  hub.InjectRawPayload(kBoardMac, junk3, 3);
  hub.InjectRawPayload(kBoardMac, junk6, 6);
  Check(!iface.IsAckMsgReceived() && iface.GetSensorsSent() == 0, "OBS", "T03.9",
        "Malformed packet lengths (3B, 6B) are silently ignored");

  // ACK with wrong session_id AND wrong protocol_version: ignored BEFORE version check.
  const uint16_t wrong_sid = static_cast<uint16_t>(sid ^ 0x00FFu);
  bool threw_on_wrong_sid = false;
  try {
    InjectAck(MakeAck(99, wrong_sid, 0x3F));
  } catch (const std::runtime_error&) {
    threw_on_wrong_sid = true;
  }
  Check(!threw_on_wrong_sid && !iface.IsAckMsgReceived(), "UNSPEC", "T03.10",
        "ACK with wrong session_id is ignored before protocol_version check (no throw)");

  // ACK with matching session_id but mismatched protocol_version throws std::runtime_error.
  for (uint16_t bad_ver : {uint16_t(3), uint16_t(5)}) {
    bool threw = false;
    std::string msg;
    try {
      InjectAck(MakeAck(bad_ver, sid, 0x3F));
    } catch (const std::runtime_error& e) {
      threw = true;
      msg = e.what();
    }
    Check(threw && msg.find("Protocol version mismatch") != std::string::npos,
          "SPEC", "T03.11",
          "ACK with protocol_version=" + std::to_string(bad_ver) +
              " throws std::runtime_error ('" + msg + "')");
    Check(!iface.IsAckMsgReceived(), "OBS", "T03.12",
          "IsAckMsgReceived() remains false after protocol_version=" + std::to_string(bad_ver) +
              " mismatch");
  }

  iface.Stop();
}

// ---------------------------------------------------------------------------
// T04: Session establishment, duplicate ACK, full command/sensor round-trip
// ---------------------------------------------------------------------------
void Test04_SessionEstablishmentAndFullFrames() {
  std::cout << "\n=== T04: Session Establishment & Full Command/Sensor Frames ===\n";
  auto& hub = g03::VirtualTransportHub::Instance();
  MasterBoardInterface iface("eth_mock0");
  uint16_t sid = 0;

  // spi_connected = 0b00101011 = 0x2B -> drivers 0,1,3,5 connected; 2,4 disconnected.
  EstablishSession(iface, 0x2B, sid);
  Check(iface.IsAckMsgReceived(), "SPEC", "T04.1", "Valid ACK sets IsAckMsgReceived()==true");

  bool spi_ok = iface.GetDriver(0)->IsConnected() && iface.GetDriver(1)->IsConnected() &&
                !iface.GetDriver(2)->IsConnected() && iface.GetDriver(3)->IsConnected() &&
                !iface.GetDriver(4)->IsConnected() && iface.GetDriver(5)->IsConnected();
  Check(spi_ok, "SPEC", "T04.2",
        "ACK spi_connected bitmask (0x2B) parsed accurately for N_SLAVES=6");

  // Duplicate ACK with different spi_connected mask must be ignored once ack_received==true.
  InjectAck(MakeAck(PROTOCOL_VERSION, sid, 0x00));
  Check(iface.GetDriver(0)->IsConnected() && iface.GetDriver(5)->IsConnected(), "OBS", "T04.3",
        "Duplicate ACK after handshake is ignored (spi_connected unchanged)");

  // Configure motor 0 / driver 0 command and send full 172-byte command packet.
  iface.GetDriver(0)->Enable();
  iface.GetDriver(0)->SetTimeout(25);
  iface.GetMotor(0)->Enable();
  iface.GetMotor(0)->SetPositionReference(static_cast<float>(M_PI));
  iface.GetMotor(0)->SetCurrentReference(1.5f);
  iface.GetMotor(0)->SetKp(2.0f);
  iface.GetMotor(0)->SetKd(0.05f);
  iface.GetMotor(0)->SetSaturationCurrent(3.0);

  hub.ClearSentFrames();
  Check(iface.SendCommand() == 0, "SPEC", "T04.4", "SendCommand() returns 0 in ACTIVE_CONTROL");
  Check(hub.SentFrames().size() == 1, "OBS", "T04.5", "SendCommand() emitted 1 frame");
  const auto& cmd_frame = hub.SentFrames().back();
  Check(cmd_frame.payload.size() == sizeof(command_packet_t), "SPEC", "T04.6",
        "Command payload size == 172 bytes (no shrinking)");
  Check(cmd_frame.wire_eth_frame.size() == ETH_RECV_SIZE_MIN + sizeof(command_packet_t),
        "SPEC", "T04.7", "Command Ethernet wire frame == 188 bytes (16B header + 172B payload)");

  command_packet_t sent_cmd{};
  std::memcpy(&sent_cmd, cmd_frame.payload.data(), sizeof(command_packet_t));
  Check(sent_cmd.session_id == sid && sent_cmd.command_index == 0, "SPEC", "T04.8",
        "Command packet carries matching session_id and command_index==0");
  const uint16_t expected_mode = UD_COMMAND_MODE_ES | UD_COMMAND_MODE_EM1 | 25u;
  Check(sent_cmd.dual_motor_driver_command_packets[0].mode == expected_mode, "SPEC", "T04.9",
        "Driver 0 mode bits (ES|EM1|timeout=25) encoded accurately");
  Check(iface.GetCmdPacketIndex() == 1 && iface.GetCmdSent() == 1, "SPEC", "T04.10",
        "After 1st SendCommand(): GetCmdPacketIndex()==1, GetCmdSent()==1");

  // Inject full 208-byte sensor packet (header/fw actual size) with matching session_id.
  sensor_packet_t sp = MakeSensor(sid, 100, 0, 0);
  sp.imu.accelerometer[0] = static_cast<int16_t>(1 << IMU_QN_ACC);  // 1.0 g -> 9.80665 m/s^2
  sp.powerboard.vbus = 8000;                                        // 8000 * 3.125mV = 25.0 V
  sp.dual_motor_driver_sensor_packets[0].status =
      UD_SENSOR_STATUS_SE | UD_SENSOR_STATUS_M1E | UD_SENSOR_STATUS_M1R | UD_SENSOR_STATUS_IDX1D;
  sp.dual_motor_driver_sensor_packets[0].position[0] = (1 << UD_QN_POS);  // 1 rev -> 2*pi rad
  sp.dual_motor_driver_sensor_packets[0].velocity[0] = 1;                 // deadband clamp -> 0
  sp.dual_motor_driver_sensor_packets[0].velocity[1] = -1;                // deadband clamp -> 0
  sp.dual_motor_driver_sensor_packets[0].current[0] = (2 << UD_QN_IQ);    // 2.0 A

  InjectSensor(sp);
  iface.ParseSensorData();

  Check(iface.GetSensorsSent() == 1 && iface.GetSensorsLost() == 0 &&
            iface.GetLastRecvCmdIndex() == 0,
        "SPEC", "T04.11", "Valid sensor packet accepted (sent=1, lost=0, last_cmd=0)");
  Check(std::fabs(iface.imu_data_accelerometer(0) - 9.80665f) < 1e-3f &&
            std::fabs(iface.powerboard_voltage() - 25.0f) < 1e-3f,
        "SPEC", "T04.12", "IMU accel (9.80665 m/s^2) and PowerBoard vbus (25.0 V) decoded");
  Check(iface.GetDriver(0)->IsEnabled() && iface.GetMotor(0)->IsEnabled() &&
            iface.GetMotor(0)->IsReady() && iface.GetMotor(0)->HasIndexBeenDetected() &&
            std::fabs(iface.GetMotor(0)->GetPosition() - static_cast<float>(2.0 * M_PI)) < 1e-4f &&
            std::fabs(iface.GetMotor(0)->GetCurrent() - 2.0f) < 1e-4f,
        "SPEC", "T04.13", "Motor/driver status flags, position (2*pi), and current (2.0 A) decoded");
  Check(iface.GetMotor(0)->GetVelocity() == 0.0f && iface.GetMotor(1)->GetVelocity() == 0.0f,
        "OBS", "T04.14", "SDK clamps raw sensor velocity == +1/-1 to 0.0f (issue #92 workaround)");

  // Sensor packet with wrong session_id must be ignored.
  const uint16_t wrong_sid = static_cast<uint16_t>(sid ^ 0x1234u);
  InjectSensor(MakeSensor(wrong_sid, 101, 5, 99));
  Check(iface.GetSensorsSent() == 1 && iface.GetSensorsLost() == 0 &&
            iface.GetLastRecvCmdIndex() == 0,
        "SPEC", "T04.15", "Sensor packet with wrong session_id is ignored");

  iface.Stop();
}

// ---------------------------------------------------------------------------
// T05: 16-bit sequence number wrap (command_index & sensor_index)
// ---------------------------------------------------------------------------
void Test05_SequenceNumberWrap() {
  std::cout << "\n=== T05: Sequence Number Wrap (uint16_t 0xFFFF -> 0x0000) ===\n";
  auto& hub = g03::VirtualTransportHub::Instance();

  // Part A: Command index wrap (0 -> 65535 -> 0 -> 1)
  {
    MasterBoardInterface iface("eth_mock0");
    uint16_t sid = 0;
    EstablishSession(iface, 0x01, sid);

    uint16_t idx_65534 = 0, idx_65535 = 0, idx_0 = 0, idx_1 = 0;
    uint16_t sidx = 0;
    for (uint32_t i = 0; i < 65538; ++i) {
      hub.ClearSentFrames();
      int rc = iface.SendCommand();
      if (rc != 0) {
        Check(false, "OBS", "T05.1", "SendCommand() unexpectedly failed at i=" + std::to_string(i));
        break;
      }
      command_packet_t cmd{};
      std::memcpy(&cmd, hub.SentFrames().back().payload.data(), sizeof(command_packet_t));
      if (i == 65534) idx_65534 = cmd.command_index;
      if (i == 65535) idx_65535 = cmd.command_index;
      if (i == 65536) idx_0 = cmd.command_index;
      if (i == 65537) idx_1 = cmd.command_index;

      // Keep 50ms control timeout alive every 512 commands.
      if ((i & 0x1FFu) == 0) {
        InjectSensor(MakeSensor(sid, sidx++, 0, cmd.command_index));
      }
    }
    Check(idx_65534 == 65534 && idx_65535 == 65535 && idx_0 == 0 && idx_1 == 1,
          "OBS", "T05.1",
          "command_index wraps cleanly 65534 -> 65535 -> 0 -> 1 over 65538 full 172B commands");
    Check(iface.GetCmdPacketIndex() == 2 && iface.GetCmdSent() == 65538, "OBS", "T05.2",
          "Post-wrap GetCmdPacketIndex()==2, GetCmdSent()==65538");
    iface.Stop();
  }

  // Part B: Sensor index lossless wrap (65534 -> 65535 -> 0 -> 1)
  {
    MasterBoardInterface iface("eth_mock0");
    uint16_t sid = 0;
    EstablishSession(iface, 0x01, sid);

    InjectSensor(MakeSensor(sid, 65534, 0, 0));
    InjectSensor(MakeSensor(sid, 65535, 0, 0));
    InjectSensor(MakeSensor(sid, 0, 0, 0));
    InjectSensor(MakeSensor(sid, 1, 0, 0));

    bool all_hist_zero = true;
    for (int i = 0; i < MAX_HIST; ++i) {
      if (iface.GetSensorHistogram(i) != 0) all_hist_zero = false;
    }
    Check(iface.GetSensorsSent() == 4 && iface.GetSensorsLost() == 0 && all_hist_zero,
          "OBS", "T05.3",
          "Lossless sensor_index wrap (65534->65535->0->1): sent=4, lost=0, hist=all 0");
    iface.Stop();
  }

  // Part C: Sensor index wrap WITH 2-packet drop (65534 -> 1, missing 65535 & 0)
  {
    MasterBoardInterface iface("eth_mock0");
    uint16_t sid = 0;
    EstablishSession(iface, 0x01, sid);

    InjectSensor(MakeSensor(sid, 65534, 0, 0));
    InjectSensor(MakeSensor(sid, 1, 0, 0));

    Check(iface.GetSensorsLost() == 2 && iface.GetSensorsSent() == 4, "OBS", "T05.4",
          "sensor_index wrap with 2 drops (65534->1): uint16 wrap math gives lost=2, sent=4");
    Check(iface.GetSensorHistogram(1) == 0, "UNSPEC", "T05.5",
          "sensor_index wrap with drop skips sensor histogram (signed int diff < 0 at line 322)");
    iface.Stop();
  }
}

// ---------------------------------------------------------------------------
// T06: Packet drop (single, burst, histogram saturation, command loss)
// ---------------------------------------------------------------------------
void Test06_PacketDropAndHistograms() {
  std::cout << "\n=== T06: Packet Drop (Single, Burst, Histogram Saturation) ===\n";
  MasterBoardInterface iface("eth_mock0");
  uint16_t sid = 0;
  EstablishSession(iface, 0x01, sid);

  // Initial baseline packet at sensor_index=10, packet_loss=0
  InjectSensor(MakeSensor(sid, 10, 0, 0));
  Check(iface.GetSensorsSent() == 1 && iface.GetSensorsLost() == 0, "SPEC", "T06.1",
        "Baseline sensor_index=10: sent=1, lost=0");

  // Single sensor drop (10 -> 12, missing 11) + single command drop (packet_loss 0 -> 1)
  InjectSensor(MakeSensor(sid, 12, 1, 1));
  Check(iface.GetSensorsLost() == 1 && iface.GetSensorsSent() == 3 &&
            iface.GetSensorHistogram(0) == 1,
        "SPEC", "T06.2", "Single sensor drop (10->12): lost=1, sent=3, sensor_hist[0]==1");
  Check(iface.GetCmdLost() == 1 && iface.GetCmdHistogram(0) == 1, "SPEC", "T06.3",
        "Single cmd drop feedback (0->1): cmd_lost=1, cmd_hist[0]==1");

  // 3-packet sensor burst drop (12 -> 16) + 3-packet command burst drop (1 -> 4)
  InjectSensor(MakeSensor(sid, 16, 4, 5));
  Check(iface.GetSensorsLost() == 4 && iface.GetSensorsSent() == 7 &&
            iface.GetSensorHistogram(2) == 1,
        "SPEC", "T06.4", "3-packet sensor burst drop (12->16): lost=4, sent=7, sensor_hist[2]==1");
  Check(iface.GetCmdLost() == 4 && iface.GetCmdHistogram(2) == 1, "SPEC", "T06.5",
        "3-packet cmd burst drop (1->4): cmd_lost=4, cmd_hist[2]==1");

  // Large burst drop exceeding MAX_HIST (25 sensor drops: 16->42; 26 cmd drops: 4->30)
  InjectSensor(MakeSensor(sid, 42, 30, 31));
  Check(iface.GetSensorsLost() == 29 && iface.GetSensorsSent() == 33 &&
            iface.GetSensorHistogram(MAX_HIST - 1) == 1,
        "OBS", "T06.6", "25-packet sensor drop clamped into sensor_hist[19]==1");
  Check(iface.GetCmdLost() == 30 && iface.GetCmdHistogram(MAX_HIST - 1) == 1, "OBS", "T06.7",
        "26-packet cmd drop clamped into cmd_hist[19]==1");

  // Out-of-bounds histogram index returns -1
  Check(iface.GetSensorHistogram(MAX_HIST) == -1 && iface.GetCmdHistogram(MAX_HIST) == -1,
        "OBS", "T06.8", "GetSensorHistogram(MAX_HIST)==-1 and GetCmdHistogram(MAX_HIST)==-1");

  iface.Stop();
}

// ---------------------------------------------------------------------------
// T07: Duplicate & out-of-order sensor packets
// ---------------------------------------------------------------------------
void Test07_DuplicateAndOutOfOrderPackets() {
  std::cout << "\n=== T07: Duplicate & Out-of-Order Sensor Packets ===\n";
  MasterBoardInterface iface("eth_mock0");
  uint16_t sid = 0;
  EstablishSession(iface, 0x01, sid);

  InjectSensor(MakeSensor(sid, 50, 0, 10));
  Check(iface.GetSensorsSent() == 1 && iface.GetSensorsLost() == 0, "SPEC", "T07.1",
        "Initial packet sensor_index=50: sent=1, lost=0");

  // Duplicate sensor packet (sensor_index=50 again).
  // Upstream has no deduplication: uint16_t(50 - 50 - 1) == 65535 added to nb_sensors_lost!
  InjectSensor(MakeSensor(sid, 50, 0, 10));
  Check(iface.GetSensorsLost() == 65535 && iface.GetSensorsSent() == 1 &&
            iface.GetSensorHistogram(0) == 0,
        "UNSPEC", "T07.2",
        "Duplicate sensor_index (50->50): nb_sensors_lost jumps by 65535, sent unchanged (1), "
        "hist unchanged (no deduplication in upstream SDK)");

  // Out-of-order / regressed sensor packet (sensor_index=49 after 50).
  // uint16_t(49 - 50 - 1) == 65534 added to lost; uint16_t(49 - 50) == 65535 added to sent.
  InjectSensor(MakeSensor(sid, 49, 0, 9));
  Check(iface.GetSensorsLost() == 65535u + 65534u && iface.GetSensorsSent() == 1u + 65535u,
        "UNSPEC", "T07.3",
        "Out-of-order sensor_index (50->49): lost+=65534, sent+=65535 (unsigned wrap underflow)");

  iface.Stop();
}

// ---------------------------------------------------------------------------
// T08: Control timeout (50 ms) & reconnect / recovery via ResetTimeout()
// ---------------------------------------------------------------------------
void Test08_ControlTimeoutAndReconnect() {
  std::cout << "\n=== T08: Control Timeout (50 ms) & Reconnect (ResetTimeout) ===\n";
  auto& hub = g03::VirtualTransportHub::Instance();
  MasterBoardInterface iface("eth_mock0");
  uint16_t old_sid = 0;
  EstablishSession(iface, 0x03, old_sid);

  // Send 2 commands normally (within 50ms window).
  Check(iface.SendCommand() == 0, "SPEC", "T08.1", "1st SendCommand() succeeds");
  InjectSensor(MakeSensor(old_sid, 1, 0, 0));
  Check(iface.SendCommand() == 0, "SPEC", "T08.2", "2nd SendCommand() succeeds after sensor RX");
  const uint16_t cmd_idx_before_timeout = iface.GetCmdPacketIndex();
  Check(cmd_idx_before_timeout == 2, "SPEC", "T08.3", "cmd_packet_index==2 before timeout");

  // Sleep 65ms (> t_before_shutdown_control = 50ms) with no incoming sensor packets.
  std::this_thread::sleep_for(std::chrono::milliseconds(65));
  hub.ClearSentFrames();
  const int stops_before = hub.StopCount();

  Check(iface.SendCommand() == -1, "SPEC", "T08.4",
        "SendCommand() returns -1 after >50ms without sensor packet");
  Check(iface.IsTimeout(), "SPEC", "T08.5", "IsTimeout() becomes true");
  Check(hub.StopCount() == stops_before + 1 && !hub.IsStarted(), "OBS", "T08.6",
        "Timeout triggers Stop() on link_handler");
  Check(hub.SentFrames().empty(), "SPEC", "T08.7",
        "Timed-out SendCommand() transmits 0 packets");

  // While timed out, both SendCommand() and SendInit() fail closed with -1.
  Check(iface.SendCommand() == -1 && iface.SendInit() == -1, "OBS", "T08.8",
        "While timed out, SendCommand() and SendInit() both return -1");

  // Wait >= 5ms so GenerateSessionId() (epoch_ms) produces a distinct session_id.
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  iface.ResetTimeout();

  const uint16_t new_sid = static_cast<uint16_t>(iface.GetSessionId());
  Check(!iface.IsTimeout() && !iface.IsAckMsgReceived(), "SPEC", "T08.9",
        "ResetTimeout() clears timeout and resets ack_received to false");
  Check(new_sid != old_sid, "OBS", "T08.10",
        "ResetTimeout() generates new session_id (" + std::to_string(old_sid) + " -> " +
            std::to_string(new_sid) + ")");
  Check(iface.GetSensorsSent() == 0 && iface.GetSensorsLost() == 0 && iface.GetCmdSent() == 0 &&
            iface.GetCmdLost() == 0,
        "OBS", "T08.11", "ResetTimeout() resets packet loss & sent stats to 0");
  Check(iface.GetCmdPacketIndex() == cmd_idx_before_timeout, "UNSPEC", "T08.12",
        "ResetTimeout() does NOT reset cmd_packet_index (remains " +
            std::to_string(iface.GetCmdPacketIndex()) + ")");

  // Re-handshake: stale ACK with old_sid must be rejected; ACK with new_sid accepted.
  Check(iface.SendInit() == 0, "SPEC", "T08.13", "SendInit() succeeds after ResetTimeout()");
  InjectAck(MakeAck(PROTOCOL_VERSION, old_sid, 0x03));
  Check(!iface.IsAckMsgReceived(), "SPEC", "T08.14",
        "Stale ACK carrying old session_id is rejected after reconnect");
  InjectAck(MakeAck(PROTOCOL_VERSION, new_sid, 0x07));
  Check(iface.IsAckMsgReceived(), "SPEC", "T08.15",
        "Fresh ACK carrying new session_id re-establishes session");

  // Active control resumes; stale sensor packet with old_sid is rejected.
  hub.ClearSentFrames();
  Check(iface.SendCommand() == 0 && hub.SentFrames().size() == 1, "SPEC", "T08.16",
        "SendCommand() succeeds after reconnect");
  InjectSensor(MakeSensor(old_sid, 10, 0, 2));
  Check(iface.GetSensorsSent() == 0, "SPEC", "T08.17",
        "Stale sensor packet with old session_id is rejected after reconnect");
  InjectSensor(MakeSensor(new_sid, 0, 0, 2));
  Check(iface.GetSensorsSent() == 1 && iface.GetLastRecvCmdIndex() == 2, "SPEC", "T08.18",
        "Fresh sensor packet with new session_id is accepted after reconnect");

  iface.Stop();
}

// ---------------------------------------------------------------------------
// T09: ACK timeout (2500 ms) & recovery
// ---------------------------------------------------------------------------
void Test09_AckTimeoutAndRecovery() {
  std::cout << "\n=== T09: ACK Timeout (2500 ms) & Recovery ===\n";
  auto& hub = g03::VirtualTransportHub::Instance();
  hub.Reset();

  MasterBoardInterface iface("eth_mock0");
  Check(iface.Init() == 0, "SPEC", "T09.1", "Init() returns 0");
  Check(iface.SendInit() == 0, "SPEC", "T09.2", "1st SendInit() returns 0");

  // Within 2500ms window, retry SendInit() still succeeds.
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  Check(iface.SendInit() == 0 && !iface.IsTimeout(), "SPEC", "T09.3",
        "SendInit() retry at ~50ms succeeds (within 2500ms ACK timeout)");

  // Wait past 2500ms total since 1st SendInit().
  std::this_thread::sleep_for(std::chrono::milliseconds(2520));
  hub.ClearSentFrames();
  const int stops_before = hub.StopCount();
  Check(iface.SendInit() == -1, "SPEC", "T09.4",
        "SendInit() returns -1 after >2500ms without ACK");
  Check(iface.IsTimeout() && hub.StopCount() == stops_before + 1 && hub.SentFrames().empty(),
        "OBS", "T09.5", "ACK timeout sets IsTimeout()==true, calls Stop(), sends 0 packets");

  // Recover via ResetTimeout() and complete handshake.
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  iface.ResetTimeout();
  const uint16_t recovered_sid = static_cast<uint16_t>(iface.GetSessionId());
  Check(iface.SendInit() == 0, "SPEC", "T09.6", "SendInit() succeeds after ACK-timeout recovery");
  InjectAck(MakeAck(PROTOCOL_VERSION, recovered_sid, 0x01));
  Check(iface.IsAckMsgReceived() && !iface.IsTimeout(), "SPEC", "T09.7",
        "Session established after ACK-timeout recovery");

  iface.Stop();
}

// ---------------------------------------------------------------------------
// T10: Listener mode session adoption
// ---------------------------------------------------------------------------
void Test10_ListenerMode() {
  std::cout << "\n=== T10: Listener Mode Session Adoption ===\n";
  auto& hub = g03::VirtualTransportHub::Instance();
  hub.Reset();

  MasterBoardInterface listener("eth_listen0", true);
  Check(listener.Init() == 0, "SPEC", "T10.1", "Listener Init() returns 0");
  Check(listener.GetSessionId() == -1, "SPEC", "T10.2",
        "Listener initial GetSessionId()==-1");
  Check(listener.SendCommand() == -1, "SPEC", "T10.3",
        "Listener SendCommand() returns -1 (read-only)");

  // Mid-session sensor packet adopts session_id=0x1234.
  InjectSensor(MakeSensor(0x1234, 7, 0, 3));
  Check(listener.GetSessionId() == 0x1234 && listener.GetSensorsSent() == 1, "OBS", "T10.4",
        "Listener adopts session_id=0x1234 from first sensor packet");

  // Sensor packet from different session_id=0x5678 is ignored.
  InjectSensor(MakeSensor(0x5678, 8, 0, 4));
  Check(listener.GetSensorsSent() == 1, "OBS", "T10.5",
        "Listener ignores sensor packet from different session_id");

  // ACK packet in listener mode switches session_id to 0x5678 and resets stats.
  InjectAck(MakeAck(PROTOCOL_VERSION, 0x5678, 0x03));
  Check(listener.GetSessionId() == 0x5678 && listener.IsAckMsgReceived() &&
            listener.GetSensorsSent() == 0,
        "OBS", "T10.6",
        "Listener adopts new session_id=0x5678 on ACK and resets packet loss stats");

  listener.Stop();
}

}  // namespace

int main() {
  std::cout << "OpenPeripheralCore G03: ODRI master_board_sdk Offline Session Test Harness\n";
  std::cout << "Upstream protocol version: " << PROTOCOL_VERSION << "\n";

  Test01_ProtocolConstantsAndWireSizes();
  Test02_InitAndInterfaceRouting();
  Test03_PreHandshakeAndProtocolVersion();
  Test04_SessionEstablishmentAndFullFrames();
  Test05_SequenceNumberWrap();
  Test06_PacketDropAndHistograms();
  Test07_DuplicateAndOutOfOrderPackets();
  Test08_ControlTimeoutAndReconnect();
  Test09_AckTimeoutAndRecovery();
  Test10_ListenerMode();

  std::cout << "\n========================================\n";
  std::cout << "G03 SUMMARY: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
  std::cout << "NOTE: command loss counter rollover is out of scope.\n";
  std::cout << "========================================\n";
  return (g_fail == 0) ? 0 : 1;
}
