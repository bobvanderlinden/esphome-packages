#pragma once

#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "duco_radio.h"
#include <array>
#include <cstdint>

namespace esphome {
namespace ducobox {

// Protocol constants
static const uint8_t DUCO_MSG_NETWORK = 0x00;
static const uint8_t DUCO_MSG_JOIN1 = 0x01;
static const uint8_t DUCO_MSG_JOIN2 = 0x02;
static const uint8_t DUCO_MSG_JOIN3 = 0x03;
static const uint8_t DUCO_MSG_JOIN4 = 0x04;
static const uint8_t DUCO_MSG_ACK = 0x06;
static const uint8_t DUCO_MSG_MESSAGE = 0x07;

// Ventilation modes
enum class VentilationMode : uint8_t {
  VENT_AUTO = 0x00,
  VENT_LOW = 0x04,
  VENT_MIDDLE = 0x05,
  VENT_HIGH = 0x06,
  VENT_NOT_HOME = 0x07,
};

enum class EnrollmentProfile : uint8_t {
  LEGACY_CO2,
  RF_BATTERY,
};

// Device states
enum class DucoDeviceState : uint8_t {
  NOT_INITIALIZED = 0x00,
  JOIN1 = 0x01,
  JOIN2 = 0x02,
  JOIN3 = 0x03,
  JOIN4 = 0x04,
  JOIN_SUCCESSFUL = 0x05,
  DISJOIN_REQUEST = 0x0A,
  DISJOIN_WAITING_FOR_ACK = 0x0B,
  DISJOIN_WAITING_FOR_CONFIRMATION = 0x0C,
  DISJOINTED = 0x0D,
  INITIALIZED = 0x14,
};

// Temporary network ID used during join sequence
static const std::array<uint8_t, 4> JOIN_NETWORK_ID = {0x00, 0x00, 0x7C, 0x3E};

// Maximum packet data size (32 bytes total - 9 bytes header = 23 bytes data)
static const size_t MAX_PACKET_DATA_SIZE = 23;
static const size_t MAX_PACKET_SIZE = 32;

// Outbox message structure
struct OutboxMessage {
  uint8_t message_type{0};
  std::array<uint8_t, 4> network_id{};
  uint8_t source_address{0};
  uint8_t destination_address{0};
  uint8_t original_source_address{0};
  uint8_t original_destination_address{0};
  uint8_t counter{0};
  uint8_t rssi{0};
  std::array<uint8_t, MAX_PACKET_DATA_SIZE> data{};
  uint8_t data_length{0};

  bool has_sent{false};
  bool wait_for_ack{false};
  bool ack_received{false};
  uint32_t ack_timer{0};
  uint8_t send_retries{0};
};

// A requested ventilation mode, resent in rounds until the Ducobox acknowledges it.
struct ModeRequest {
  enum class State : uint8_t { IDLE, IN_FLIGHT, WAITING };
  State state{State::IDLE};
  VentilationMode mode{VentilationMode::VENT_AUTO};
  bool permanent{false};
  size_t outbox_index{0};  // Only valid while IN_FLIGHT.
  uint8_t failed_rounds{0};
  uint32_t wait_started{0};
  // The unacknowledged request this one replaced. Its late confirmation is not a new choice.
  bool has_replaced{false};
  VentilationMode replaced_mode{VentilationMode::VENT_AUTO};
  bool replaced_permanent{false};
};

// Inbox message structure
struct InboxMessage {
  uint8_t message_type{0};
  std::array<uint8_t, 4> network_id{};
  uint8_t source_address{0};
  uint8_t destination_address{0};
  uint8_t original_source_address{0};
  uint8_t original_destination_address{0};
  uint8_t counter{0};
  uint8_t rssi{0};
  uint8_t rssi_sender{0};
  uint8_t lqi{0};
  std::array<uint8_t, MAX_PACKET_DATA_SIZE> data{};
  uint8_t data_length{0};
  uint8_t length{0};

  bool message_processed{true};
  uint32_t time_received{0};
};

// Persistent storage structure
struct DucoboxPersistentState {
  std::array<uint8_t, 4> network_id{};
  uint8_t device_address{0};
  bool valid{false};
} __attribute__((packed));

// Last reported mode. The DucoBox acknowledges a subscribe but does not answer it with the mode.
struct DucoboxSavedMode {
  VentilationMode mode{VentilationMode::VENT_AUTO};
  bool permanent{false};
} __attribute__((packed));

class DucoboxFan;

class DucoboxComponent : public Component, public RadioListener {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // CC1101 Listener interface
  void on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) override;

  // Configuration setters
  void set_cc1101(DucoRadio *cc1101) { this->cc1101_ = cc1101; }

  void set_enrollment_profile(EnrollmentProfile profile) { this->enrollment_profile_ = profile; }

  // Public API
  void start_join();
  void start_disjoin();
  void send_ventilation_mode(VentilationMode mode, bool permanent);
  void send_ventilation_mode_with_percentage(uint8_t percentage);
  void send_subscribe_message();
  void enable_installer_mode();
  void disable_installer_mode();
  void set_temperature(int temperature);

  // State getters
  DucoDeviceState get_device_state() const { return this->device_state_; }
  VentilationMode get_current_ventilation_mode() const { return this->current_ventilation_mode_; }
  bool get_permanent_mode() const { return this->permanent_ventilation_mode_; }
  bool get_mode_request_failed() const { return this->mode_request_failed_; }
  bool get_installer_mode_active() const { return this->installer_mode_active_; }
  uint8_t get_device_address() const { return this->device_address_; }
  const std::array<uint8_t, 4> &get_network_id() const { return this->network_id_; }
  float get_last_rssi() const { return this->last_rssi_; }
  uint8_t get_last_lqi() const { return this->last_lqi_; }
  uint32_t get_messages_received() const { return this->messages_received_; }
  uint32_t get_messages_sent() const { return this->messages_sent_; }

  // Subcomponent registration
  void register_fan(DucoboxFan *fan) { this->fan_ = fan; }

  // Callback for state changes
  void add_on_state_callback(std::function<void()> &&callback) { this->state_callback_.add(std::move(callback)); }

 protected:
  // CC1101 reference
  DucoRadio *cc1101_{nullptr};

  EnrollmentProfile enrollment_profile_{EnrollmentProfile::LEGACY_CO2};

  // Device state
  DucoDeviceState device_state_{DucoDeviceState::NOT_INITIALIZED};
  std::array<uint8_t, 4> network_id_{};
  uint8_t device_address_{0};
  uint8_t message_counter_{1};
  int temperature_{210};  // Temperature in 0.1 degrees C (21.0 C = 210)

  // Ventilation state
  VentilationMode current_ventilation_mode_{VentilationMode::VENT_AUTO};
  bool permanent_ventilation_mode_{false};
  uint8_t override_percentage_{0};
  bool installer_mode_active_{false};

  ModeRequest mode_request_{};
  bool mode_request_failed_{false};

  // Statistics
  float last_rssi_{0};
  uint8_t last_lqi_{0};
  uint32_t messages_received_{0};
  uint32_t messages_sent_{0};

  // Message queues
  static const size_t OUTBOX_SIZE = 3;
  static const size_t INBOX_SIZE = 3;
  std::array<OutboxMessage, OUTBOX_SIZE> outbox_{};
  std::array<InboxMessage, INBOX_SIZE> inbox_{};

  // Persistent storage
  ESPPreferenceObject pref_;
  ESPPreferenceObject mode_pref_;

  // Subcomponents
  DucoboxFan *fan_{nullptr};

  // Callbacks
  CallbackManager<void()> state_callback_{};

  // Internal methods
  void load_preferences_();
  void save_preferences_();
  void save_mode_();
  void restore_mode_(const DucoboxSavedMode &saved);

  // Message processing
  void process_new_messages_();
  void process_message_(size_t inbox_index);
  void process_network_packet_(size_t inbox_index);
  void process_received_ack_(size_t inbox_index);
  void process_overheard_message_(size_t inbox_index);
  void parse_message_command_(size_t inbox_index);
  bool process_new_ventilation_mode_(size_t inbox_index, uint8_t command_number, uint8_t start_byte);

  // Join sequence
  void process_join2_packet_(size_t inbox_index);
  void send_join3_packet_(size_t inbox_index);
  bool join_packet_valid_network_id_(size_t inbox_index);
  void process_join4_packet_(size_t inbox_index);
  void send_join4_finish_packet_(size_t inbox_index);
  void finish_disjoin_(size_t inbox_index);

  // Mode request handling
  void send_mode_request_();
  void update_mode_request_();
  void mode_request_round_failed_();
  void stop_mode_request_();
  void set_mode_request_failed_(bool failed);

  // ACK handling
  void check_for_ack_();
  bool send_ack_(size_t inbox_index);
  void wait_for_ack_(size_t outbox_index);

  // Packet encoding/decoding
  bool parse_packet_(const std::vector<uint8_t> &packet, float rssi, uint8_t lqi, size_t inbox_index);
  std::vector<uint8_t> encode_packet_(const OutboxMessage &msg);

  // Outbox management
  size_t get_outbox_free_spot_();
  size_t get_inbox_free_spot_();
  void reset_outbox_message_(size_t index);
  bool send_outbox_message_(size_t outbox_index);
  void prefill_packet_(OutboxMessage &msg, uint8_t destination_address);
  void prefill_packet_(OutboxMessage &msg, uint8_t destination_address, uint8_t original_source, uint8_t original_dest);
  uint8_t update_message_counter_();

  // Command helpers
  void set_command_length_(OutboxMessage &msg, uint8_t command_number, uint8_t command_length);
  uint8_t get_command_length_(uint8_t byte1, uint8_t byte2, uint8_t command_number);
  void prepare_ventilation_mode_message_(size_t outbox_index, uint8_t command_number, bool set_permanent,
                                         bool set_ventilation_mode, VentilationMode mode, uint8_t percentage,
                                         int temp, bool subscribe, bool activate_installer_mode,
                                         uint8_t button_presses);

  // Utility
  bool matching_network_id_(const std::array<uint8_t, 4> &id) const;
  uint8_t convert_rssi_(uint8_t rssi) const;
  void notify_state_change_();
};

}  // namespace ducobox
}  // namespace esphome
