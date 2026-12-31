// Host regression tests. Link with ducobox.cpp and the ESPHome host runtime.
// No radio hardware is needed. This file is intentionally not a firmware build.
#include "../components/ducobox/ducobox.h"
#include "host_radio_double.h"
#include <algorithm>
#include <cassert>
#include <limits>

using namespace esphome::ducobox;

class ProtocolTestComponent : public DucoboxComponent {
 public:
  using DucoboxComponent::check_for_ack_;
  using DucoboxComponent::convert_rssi_;
  using DucoboxComponent::mode_request_;
  using DucoboxComponent::restore_mode_;
  using DucoboxComponent::update_mode_request_;
  using DucoboxComponent::device_address_;
  using DucoboxComponent::device_state_;
  using DucoboxComponent::encode_packet_;
  using DucoboxComponent::get_command_length_;
  using DucoboxComponent::get_outbox_free_spot_;
  using DucoboxComponent::inbox_;
  using DucoboxComponent::network_id_;
  using DucoboxComponent::message_counter_;
  using DucoboxComponent::outbox_;
  using DucoboxComponent::parse_packet_;
  using DucoboxComponent::process_message_;
  using DucoboxComponent::reset_outbox_message_;
  using DucoboxComponent::send_outbox_message_;
  using DucoboxComponent::set_command_length_;

  ProtocolTestComponent() {
    for (auto &message : this->outbox_) {
      message.has_sent = true;
    }
    this->network_id_ = {0x12, 0x34, 0x56, 0x78};
  }

  void receive_command(const std::vector<uint8_t> &data) {
    OutboxMessage message;
    message.message_type = DUCO_MSG_MESSAGE;
    message.network_id = this->network_id_;
    message.source_address = 1;
    message.original_source_address = 1;
    message.destination_address = this->device_address_;
    message.original_destination_address = this->device_address_;
    message.data_length = data.size();
    std::copy(data.begin(), data.end(), message.data.begin());
    assert(this->parse_packet_(this->encode_packet_(message), -90.0f, 42, 0));
    this->process_message_(0);
  }
};

static void test_framing_and_rssi() {
  ProtocolTestComponent component;
  OutboxMessage message;
  message.message_type = DUCO_MSG_MESSAGE;
  message.network_id = {0x12, 0x34, 0x56, 0x78};
  message.source_address = 31;
  message.destination_address = 30;
  message.original_source_address = 29;
  message.original_destination_address = 28;
  message.counter = 15;
  message.rssi = 96;
  message.data_length = 23;
  message.data.fill(0xAB);
  auto payload = component.encode_packet_(message);
  assert(payload.size() == 32);
  assert(payload[0] == DUCO_MSG_MESSAGE);
  assert(component.parse_packet_(payload, -90.0f, 42, 0));
  const auto &received = component.inbox_[0];
  assert(received.network_id == message.network_id);
  assert(received.source_address == 31 && received.destination_address == 30);
  assert(received.original_source_address == 29 && received.original_destination_address == 28);
  assert(received.counter == 15 && received.data_length == 23);
  assert(received.data == message.data);
  assert(received.rssi == 224);
  assert(component.convert_rssi_(received.rssi) == 96);

  for (size_t length = 0; length < 9; length++) {
    assert(!component.parse_packet_(std::vector<uint8_t>(length), -90.0f, 0, 0));
  }
  payload.push_back(0);
  assert(!component.parse_packet_(payload, -90.0f, 0, 0));
  payload.pop_back();
  assert(!component.parse_packet_(payload, std::numeric_limits<float>::quiet_NaN(), 0, 0));
  assert(component.parse_packet_(payload, -200.0f, 0, 0));
  assert(component.inbox_[0].rssi == 128);
  assert(component.parse_packet_(payload, 0.0f, 0, 0));
  assert(component.inbox_[0].rssi == 127);
  message.data_length = 24;
  assert(component.encode_packet_(message).empty());
}

static void test_command_nibbles() {
  ProtocolTestComponent component;
  OutboxMessage message;
  for (uint8_t command_number = 0; command_number < 4; command_number++) {
    component.set_command_length_(message, command_number, command_number + 1);
  }
  assert(message.data[0] == 0x12 && message.data[1] == 0x34);
  component.set_command_length_(message, 1, 5);
  assert(message.data[0] == 0x15 && message.data[1] == 0x34);
  component.set_command_length_(message, 4, 7);
  assert(message.data[0] == 0x15 && message.data[1] == 0x34);
  assert(component.get_command_length_(message.data[0], message.data[1], 0) == 1);
  assert(component.get_command_length_(message.data[0], message.data[1], 1) == 5);
}

static void test_parameters_and_malformed_commands() {
  ProtocolTestComponent component;
  component.device_state_ = DucoDeviceState::INITIALIZED;
  component.device_address_ = 7;
  // Product ID, temperature, CO2 and unavailable boot counter.
  component.receive_command({0x33, 0x33, 0x40, 0, 0, 0x40, 0, 0x49, 0x40, 0, 0x4A, 0x40, 0, 0x19});
  const auto &response = component.outbox_[0];
  assert(response.data_length == 22);
  assert(response.data[0] == 0x55 && response.data[1] == 0x55);
  assert(response.data[2] == 0x41 && response.data[5] == 0x2E && response.data[6] == 0xFE);
  for (size_t command_start = 7; command_start < 22; command_start += 5) {
    assert(response.data[command_start] == 0x41);
    assert(response.data[command_start + 3] == 0 && response.data[command_start + 4] == 0);
  }
  // Rejected before an ACK or response is prepared.
  const auto previous_data = response.data;
  component.receive_command({0x30, 0, 0x40, 0});
  assert(component.outbox_[0].data == previous_data);
  component.receive_command({0x10, 0, 0x12});
  assert(component.outbox_[0].data == previous_data);
  assert(component.inbox_[0].message_processed);
}

static void test_duplicate_join4() {
  ProtocolTestComponent component;
  component.device_state_ = DucoDeviceState::INITIALIZED;
  component.device_address_ = 7;
  OutboxMessage message;
  message.message_type = DUCO_MSG_JOIN4;
  message.network_id = component.network_id_;
  message.source_address = 1;
  message.original_source_address = 1;
  message.data_length = 6;
  std::copy(JOIN_NETWORK_ID.begin(), JOIN_NETWORK_ID.end(), message.data.begin());
  message.data[4] = 7;  // Address, not the node number in data[5].
  message.data[5] = 19;
  assert(component.parse_packet_(component.encode_packet_(message), -90.0f, 0, 0));
  component.process_message_(0);
  assert(component.outbox_[0].message_type == DUCO_MSG_ACK);
  assert(component.outbox_[0].source_address == 7);
  assert(component.device_state_ == DucoDeviceState::INITIALIZED);
  component.reset_outbox_message_(0);
  component.outbox_[0].has_sent = true;
  message.data_length = 4;
  assert(component.parse_packet_(component.encode_packet_(message), -90.0f, 0, 0));
  component.process_message_(0);
  assert(component.outbox_[0].message_type == 0);
}

static void test_unjoined_controls_and_failed_transmit() {
  ProtocolTestComponent component;
  component.send_ventilation_mode(VentilationMode::VENT_HIGH, false);
  component.send_ventilation_mode_with_percentage(50);
  component.send_subscribe_message();
  component.enable_installer_mode();
  component.disable_installer_mode();
  component.start_disjoin();
  for (const auto &message : component.outbox_) {
    assert(message.has_sent && message.message_type == 0);
  }
  component.reset_outbox_message_(0);
  component.outbox_[0].wait_for_ack = true;
  component.send_outbox_message_(0);  // No transport configured.
  assert(component.outbox_[0].has_sent && !component.outbox_[0].wait_for_ack);
  assert(component.get_outbox_free_spot_() == 0);
}

// CRC-valid payloads from decode-91, before any identity substitution. The radio
// has already checked CRC before handing these payload bytes to the protocol.
static const std::vector<uint8_t> CAPTURED_JOIN2 = {
    0x02, 0x00, 0x17, 0x15, 0x59, 0x08, 0x02, 0x02, 0xFF, 0x00, 0x16, 0xD4, 0xEE};
static const std::vector<uint8_t> CAPTURED_JOIN3 = {
    0x03, 0x00, 0x17, 0x15, 0x59, 0x00, 0x40, 0x13, 0xFF, 0x00, 0x16, 0xD4, 0xEE, 0x08};
static const std::vector<uint8_t> CAPTURED_JOIN4 = {
    0x04, 0x00, 0x17, 0x15, 0x59, 0x08, 0x02, 0x0D, 0xFF, 0x00, 0x16, 0xD4, 0xEE, 0x02, 0x02};

static std::vector<uint8_t> own_identity(std::vector<uint8_t> packet) {
  std::copy(JOIN_NETWORK_ID.begin(), JOIN_NETWORK_ID.end(), packet.begin() + 9);
  return packet;
}

static void receive_payload(ProtocolTestComponent &component, const std::vector<uint8_t> &packet) {
  assert(component.parse_packet_(packet, -90.0f, 42, 0));
  component.process_message_(0);
}

static void release_outbox(ProtocolTestComponent &component) {
  for (auto &message : component.outbox_) {
    message.has_sent = true;
    message.wait_for_ack = false;
  }
}

static void test_production_enrollment_profiles() {
  for (const auto profile : {EnrollmentProfile::LEGACY_CO2, EnrollmentProfile::RF_BATTERY}) {
    const bool battery = profile == EnrollmentProfile::RF_BATTERY;
    host_test::reset_radio();
    DucoRadio radio;  // Only host_support.cpp is linked, not duco_radio.cpp.
    ProtocolTestComponent component;
    if (battery) {
      component.set_enrollment_profile(profile);
    }  // Deliberately exercise the unchanged default for legacy.
    component.set_cc1101(&radio);
    component.start_join();
    const std::vector<uint8_t> legacy_join1 = {
        0x01, 0x00, 0x00, 0x7C, 0x3E, 0x08, 0x02, 0x01, 0x00, 0x00, 0x00, 0x0C};
    const std::vector<uint8_t> battery_join1 = {
        0x01, 0x00, 0x00, 0x7C, 0x3E, 0x08, 0x02, 0x01, 0xFF, 0x08};
    assert(host_test::packets.size() == 1);
    assert(host_test::packets.back() == (battery ? battery_join1 : legacy_join1));
    assert(component.get_device_state() == DucoDeviceState::JOIN1);

    // The real controller identity must not be accepted as ours.
    receive_payload(component, CAPTURED_JOIN2);
    assert(host_test::packets.size() == 1);
    assert(component.get_device_state() == DucoDeviceState::JOIN1);
    auto short_join2 = own_identity(CAPTURED_JOIN2);
    short_join2.pop_back();
    receive_payload(component, short_join2);
    assert(host_test::packets.size() == 1);

    // Parse the complete captured JOIN3 as well, but never adopt its identity.
    assert(component.parse_packet_(CAPTURED_JOIN3, -90.0f, 42, 0));
    assert(component.inbox_[0].message_type == DUCO_MSG_JOIN3);
    assert(component.inbox_[0].counter == 3 && component.inbox_[0].data[4] == 8);
    assert(component.inbox_[0].destination_address == 1);
    component.process_message_(0);
    component.message_counter_ = 2;
    receive_payload(component, own_identity(CAPTURED_JOIN2));
    assert(component.get_device_state() == DucoDeviceState::JOIN3);
    auto expected_join3 = own_identity(CAPTURED_JOIN3);
    if (!battery) {
      expected_join3[7] = 0x1D;
      expected_join3[8] = 0x00;
      expected_join3[13] = 0x0C;
    }
    assert(host_test::packets.back() == expected_join3);
    assert(host_test::packets.size() == 2);

    receive_payload(component, CAPTURED_JOIN4);  // Wrong identity.
    auto wrong_network = own_identity(CAPTURED_JOIN4);
    wrong_network[4] ^= 1;
    receive_payload(component, wrong_network);
    auto short_join4 = own_identity(CAPTURED_JOIN4);
    short_join4.pop_back();  // UID + address alone must not assign.
    receive_payload(component, short_join4);
    receive_payload(component, {0x04, 0x00, 0x17, 0x15, 0x59, 0x08, 0x82, 0x2B, 0xFF});
    assert(component.get_device_state() == DucoDeviceState::JOIN3);
    assert(component.get_device_address() == 0);
    assert(host_test::packets.size() == 2);

    receive_payload(component, own_identity(CAPTURED_JOIN4));
    assert(component.get_device_state() == DucoDeviceState::JOIN_SUCCESSFUL);
    assert(component.get_device_address() == 2);
    const std::vector<uint8_t> expected_ack = {
        0x06, 0x00, 0x17, 0x15, 0x59, 0x10, static_cast<uint8_t>(battery ? 0x44 : 0x40),
        0x1D, static_cast<uint8_t>(battery ? 0xFF : 0x00)};
    // Battery ACK matches the captured assigned endpoint, not broadcast address zero.
    assert(host_test::packets.back() == expected_ack);
    receive_payload(component, own_identity(CAPTURED_JOIN4));
    assert(host_test::packets.size() == 4);  // Assignment retry is ACKed.

    if (battery) {
      for (const uint8_t previous_counter : {0, 7, 14, 15}) {
        component.device_state_ = DucoDeviceState::NOT_INITIALIZED;
        component.message_counter_ = previous_counter;
        component.start_join();
        receive_payload(component, own_identity(CAPTURED_JOIN2));
        assert((host_test::packets.back()[7] & 0x0F) == (previous_counter == 15 ? 1 : previous_counter + 1));
      }
    }
  }
}

static void test_profile_parameters_and_auto() {
  for (const auto profile : {EnrollmentProfile::LEGACY_CO2, EnrollmentProfile::RF_BATTERY}) {
    const bool battery = profile == EnrollmentProfile::RF_BATTERY;
    host_test::reset_radio();
    DucoRadio radio;
    ProtocolTestComponent component;
    component.set_cc1101(&radio);
    component.set_enrollment_profile(profile);
    component.network_id_ = {0x00, 0x17, 0x15, 0x59};
    component.device_address_ = 2;
    component.device_state_ = DucoDeviceState::INITIALIZED;
    // Exact requested parameter from decode-92, including the real network/address.
    receive_payload(component, {0x07, 0x00, 0x17, 0x15, 0x59, 0x08, 0x82, 0x2F, 0xFF,
                                0x30, 0x00, 0x40, 0x00, 0x05});
    const auto &response = host_test::packets.back();
    const std::vector<uint8_t> expected_data = {0x50, 0x00, 0x41, 0x00, 0x05, 0x00,
                                               static_cast<uint8_t>(battery ? 0x0F : 0x11)};
    assert(std::vector<uint8_t>(response.begin() + 9, response.end()) == expected_data);
    assert(host_test::packets[0][8] == (battery ? 0xFF : 0x00));  // ACK RSSI.
    assert(response[8] == (battery ? 0xFF : 0x00));
    release_outbox(component);

    for (const bool permanent : {false, true}) {
      component.send_ventilation_mode(VentilationMode::VENT_AUTO, permanent);
      const auto &packet = host_test::packets.back();
      assert(packet[13] == ((permanent ? 0x20 : 0) | 0x08 | (battery ? 1 : 0)));
      assert(packet[8] == (battery ? 0xFF : 0x00));
      release_outbox(component);
    }
    component.send_subscribe_message();
    assert(host_test::packets.back()[13] == (battery ? 1 : 0));
    assert(host_test::packets.back()[15] == 0xFF);
    release_outbox(component);

    component.receive_command({0x20, 0x00, 0x12, 0x04});
    assert(component.get_current_ventilation_mode() == VentilationMode::VENT_LOW);
    release_outbox(component);
    component.receive_command({0x20, 0x00, 0x12, 0x01});
    assert(component.get_current_ventilation_mode() ==
           (battery ? VentilationMode::VENT_AUTO : VentilationMode::VENT_LOW));
    if (battery) {
      assert(host_test::packets.back()[13] == 1);  // AUTO response also uses wire mode 1.
    }
    release_outbox(component);
    component.receive_command({0x20, 0x00, 0x12, static_cast<uint8_t>(battery ? 0x09 : 0x08)});
    assert(component.get_current_ventilation_mode() == VentilationMode::VENT_AUTO);
    assert(component.get_permanent_mode());
    assert(host_test::packets.back()[13] == (battery ? 0x21 : 0x20));
    release_outbox(component);
    // Preserve legacy measured-RSSI mapping on network repeats, while every
    // battery transmission uses the captured FF sender RSSI.
    receive_payload(component, {0x00, 0x00, 0x17, 0x15, 0x59, 0x08, 0x02, 0x03, 0xFF, 0x00});
    assert(host_test::packets.back()[0] == DUCO_MSG_NETWORK);
    assert(host_test::packets.back()[8] == (battery ? 0xFF : 96));
  }
}

static void test_join_transmit_errors() {
  host_test::reset_radio();
  DucoRadio radio;
  ProtocolTestComponent component;
  component.set_cc1101(&radio);
  component.set_enrollment_profile(EnrollmentProfile::RF_BATTERY);
  host_test::transmit_error = RadioError::TIMEOUT;
  component.start_join();
  assert(component.get_device_state() == DucoDeviceState::NOT_INITIALIZED);
  assert(component.get_messages_sent() == 0);
  host_test::transmit_error = RadioError::NONE;
  component.start_join();
  host_test::transmit_error = RadioError::PARAMS;
  receive_payload(component, own_identity(CAPTURED_JOIN2));
  assert(component.get_device_state() == DucoDeviceState::NOT_INITIALIZED);
  assert(component.get_messages_sent() == 1);
  assert(component.get_outbox_free_spot_() == 0);

  host_test::transmit_error = RadioError::NONE;
  component.start_join();
  receive_payload(component, own_identity(CAPTURED_JOIN2));
  assert(component.get_device_state() == DucoDeviceState::JOIN3);
  const auto sent_before_assignment = component.get_messages_sent();
  host_test::transmit_error = RadioError::TIMEOUT;
  receive_payload(component, own_identity(CAPTURED_JOIN4));
  assert(component.get_device_state() == DucoDeviceState::JOIN3);
  assert(component.get_messages_sent() == sent_before_assignment);
  host_test::transmit_error = RadioError::NONE;
  receive_payload(component, own_identity(CAPTURED_JOIN4));
  assert(component.get_device_state() == DucoDeviceState::JOIN_SUCCESSFUL);
  assert(component.get_messages_sent() == sent_before_assignment + 1);
}

static void test_overheard_mode_changes() {
  host_test::reset_radio();
  DucoRadio radio;
  ProtocolTestComponent component;
  component.set_cc1101(&radio);
  component.set_enrollment_profile(EnrollmentProfile::RF_BATTERY);
  component.device_state_ = DucoDeviceState::INITIALIZED;
  component.device_address_ = 3;
  // Captured from the Ducobox to panel 4 after pressing 1, 2, 3 (permanent) and Auto.
  auto overhear = [&](uint8_t source_byte, uint8_t network_byte, uint8_t mode) {
    assert(component.parse_packet_({0x07, 0x12, 0x34, 0x56, network_byte, source_byte, 0x02, 0x43, 0xFF, 0x20, 0x00, 0x12, mode},
                                   -58.0f, 44, 0));
    component.process_message_(0);
  };
  auto check = [&](VentilationMode mode, bool permanent) {
    assert(component.get_current_ventilation_mode() == mode && component.get_permanent_mode() == permanent);
  };
  overhear(0x09, 0x78, 0x0C);
  check(VentilationMode::VENT_LOW, true);
  overhear(0x09, 0x78, 0x0D);
  check(VentilationMode::VENT_MIDDLE, true);
  overhear(0x09, 0x78, 0x0E);
  check(VentilationMode::VENT_HIGH, true);
  overhear(0x09, 0x78, 0x00);
  check(VentilationMode::VENT_AUTO, false);
  // Other senders and other networks must not change our state.
  overhear(0x11, 0x78, 0x0E);
  overhear(0x09, 0x79, 0x0E);
  check(VentilationMode::VENT_AUTO, false);
  // Never ACK or answer on behalf of the panel.
  assert(host_test::packets.empty());
}

struct ModeRequestFixture {
  DucoRadio radio;
  ProtocolTestComponent component;

  ModeRequestFixture() {
    host_test::reset_radio();
    component.set_cc1101(&radio);
    component.set_enrollment_profile(EnrollmentProfile::RF_BATTERY);
    component.device_state_ = DucoDeviceState::INITIALIZED;
    component.device_address_ = 3;
  }
  // Move every timer into the past instead of sleeping.
  void step() {
    for (auto &message : component.outbox_) message.ack_timer -= 60000;
    component.mode_request_.wait_started -= 60000;
    component.check_for_ack_();
    component.update_mode_request_();
  }
  void steps(unsigned count) {
    while (count--) this->step();
  }
  void receive(const std::vector<uint8_t> &packet) {
    assert(component.parse_packet_(packet, -58.0f, 44, 0));
    component.process_message_(0);
  }
  void acknowledge_last() {
    const uint8_t counter = host_test::packets.back()[7] & 0x0F;
    this->receive({0x06, 0x12, 0x34, 0x56, 0x78, 0x08, 0xC2, static_cast<uint8_t>(0x30 | counter), 0xFF});
  }
  void panel_reports(uint8_t mode) {
    this->receive({0x07, 0x12, 0x34, 0x56, 0x78, 0x09, 0x02, 0x43, 0xFF, 0x20, 0x00, 0x12, mode});
  }
  bool idle() const { return component.mode_request_.state == ModeRequest::State::IDLE; }
};

static void test_mode_request_rounds() {
  ModeRequestFixture fixture;
  auto &component = fixture.component;
  component.send_ventilation_mode(VentilationMode::VENT_MIDDLE, true);
  fixture.steps(100);
  // Five rounds of four attempts; every round is a new message with its own counter.
  assert(host_test::packets.size() == 20);
  for (size_t position = 0; position < 20; position++) {
    assert((host_test::packets[position][7] == host_test::packets[position / 4 * 4][7]));
    if (position >= 4) assert(host_test::packets[position][7] != host_test::packets[position - 4][7]);
    assert(host_test::packets[position][13] == host_test::packets[0][13]);
  }
  assert(fixture.idle() && component.get_mode_request_failed());

  // A later request that arrives in its second round clears the failure and stops.
  host_test::packets.clear();
  component.send_ventilation_mode(VentilationMode::VENT_AUTO, false);
  while (host_test::packets.size() < 5) fixture.step();
  assert(component.get_mode_request_failed());
  fixture.acknowledge_last();
  assert(fixture.idle() && !component.get_mode_request_failed());
  fixture.steps(100);
  assert(host_test::packets.size() == 5);
}

static void test_mode_request_is_superseded() {
  ModeRequestFixture fixture;
  auto &component = fixture.component;
  // A panel choice wins, both during an attempt and between rounds.
  component.send_ventilation_mode(VentilationMode::VENT_MIDDLE, true);
  fixture.panel_reports(0x04);
  assert(fixture.idle() && component.get_current_ventilation_mode() == VentilationMode::VENT_LOW);
  fixture.steps(100);
  assert(host_test::packets.size() == 1);
  component.send_ventilation_mode(VentilationMode::VENT_MIDDLE, true);
  while (component.mode_request_.state != ModeRequest::State::WAITING) fixture.step();
  fixture.panel_reports(0x06);
  host_test::packets.clear();
  fixture.steps(100);
  assert(host_test::packets.empty() && !component.get_mode_request_failed());

  // A new request replaces the old one. The old one's late confirmation does not stop it.
  component.send_ventilation_mode(VentilationMode::VENT_MIDDLE, true);
  component.send_ventilation_mode(VentilationMode::VENT_AUTO, false);
  assert(host_test::packets.size() == 2);
  fixture.panel_reports(0x0D);
  assert(!fixture.idle());
  while (host_test::packets.size() < 7) fixture.step();
  for (size_t position = 1; position < 7; position++) assert(host_test::packets[position][13] == 0x09);
  // Its own confirmation settles it, also when the ACK was lost.
  fixture.panel_reports(0x00);
  assert(fixture.idle());
}

static void test_mode_request_transmit_error() {
  ModeRequestFixture fixture;
  host_test::transmit_error = RadioError::TIMEOUT;
  fixture.component.send_ventilation_mode(VentilationMode::VENT_LOW, false);
  fixture.steps(100);
  assert(host_test::packets.size() == 5);
  assert(fixture.idle() && fixture.component.get_mode_request_failed());
}

static void test_restored_mode() {
  ProtocolTestComponent component;
  component.restore_mode_({VentilationMode::VENT_MIDDLE, true});
  assert(component.get_current_ventilation_mode() == VentilationMode::VENT_MIDDLE && component.get_permanent_mode());
  component.restore_mode_({static_cast<VentilationMode>(0x03), false});
  assert(component.get_current_ventilation_mode() == VentilationMode::VENT_MIDDLE && component.get_permanent_mode());
}

int main() {
  test_restored_mode();
  test_mode_request_rounds();
  test_mode_request_is_superseded();
  test_mode_request_transmit_error();
  test_overheard_mode_changes();
  test_production_enrollment_profiles();
  test_profile_parameters_and_auto();
  test_join_transmit_errors();
  test_framing_and_rssi();
  test_command_nibbles();
  test_parameters_and_malformed_commands();
  test_duplicate_join4();
  test_unjoined_controls_and_failed_transmit();
}
