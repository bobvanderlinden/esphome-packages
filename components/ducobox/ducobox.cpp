#include "ducobox.h"
#include "esphome/core/log.h"
#include "esphome/core/application.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox";

// ACK timeout and retry settings
static const uint32_t ACK_TIMEOUT_MS = 300;
static const uint8_t MAX_SEND_RETRIES = 3;

// Quick retries tend to fail together, so repeat a failed mode request as a new message after these delays.
static const uint32_t MODE_REQUEST_DELAYS_MS[] = {2000, 4000, 8000, 15000};

void DucoboxComponent::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox...");

  // Register as CC1101 listener
  if (this->cc1101_ != nullptr) {
    this->cc1101_->register_listener(this);
    this->cc1101_->begin_rx();
  }

  // Initialize message queues
  for (auto &msg : this->outbox_) {
    msg.has_sent = true;  // Mark as available
  }
  for (auto &msg : this->inbox_) {
    msg.message_processed = true;  // Mark as available
  }

  // Load persistent state
  this->load_preferences_();

  if (this->device_state_ == DucoDeviceState::INITIALIZED) {
    // Send subscribe message to get current ventilation state
    ESP_LOGI(TAG, "Device initialized, sending subscribe message");
    this->send_subscribe_message();
  }
}

void DucoboxComponent::loop() {
  // Process incoming messages
  this->process_new_messages_();

  // Check for ACK timeouts and retries
  this->check_for_ack_();
  this->update_mode_request_();

  // Check if join succeeded and update device state
  if (this->device_state_ == DucoDeviceState::JOIN_SUCCESSFUL) {
    this->device_state_ = DucoDeviceState::INITIALIZED;
    this->save_preferences_();
    this->notify_state_change_();
    ESP_LOGI(TAG, "Join successful! Device address: %u, Network ID: %02X%02X%02X%02X",
             this->device_address_, this->network_id_[0], this->network_id_[1],
             this->network_id_[2], this->network_id_[3]);
  }

  // Check if disjoin completed
  if (this->device_state_ == DucoDeviceState::DISJOINTED) {
    this->device_state_ = DucoDeviceState::NOT_INITIALIZED;
    this->save_preferences_();
    this->notify_state_change_();
    ESP_LOGI(TAG, "Disjoin completed");
  }
}

void DucoboxComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Ducobox:");
  ESP_LOGCONFIG(TAG, "  Device State: %d", static_cast<int>(this->device_state_));
  ESP_LOGCONFIG(TAG, "  Actual message counters: received=%u sent=%u", this->messages_received_, this->messages_sent_);
  if (this->device_state_ == DucoDeviceState::INITIALIZED) {
    ESP_LOGCONFIG(TAG, "  Device Address: %u", this->device_address_);
    ESP_LOGCONFIG(TAG, "  Network ID: %02X%02X%02X%02X",
                  this->network_id_[0], this->network_id_[1],
                  this->network_id_[2], this->network_id_[3]);
  }
}

void DucoboxComponent::load_preferences_() {
  this->pref_ = global_preferences->make_preference<DucoboxPersistentState>(fnv1_hash("ducobox"), true);

  DucoboxPersistentState state{};
  if (this->pref_.load(&state) && state.valid) {
    this->network_id_ = state.network_id;
    this->device_address_ = state.device_address;
    this->device_state_ = DucoDeviceState::INITIALIZED;
    ESP_LOGI(TAG, "Loaded persistent state: address=%u, network=%02X%02X%02X%02X",
             this->device_address_, this->network_id_[0], this->network_id_[1],
             this->network_id_[2], this->network_id_[3]);
  } else {
    ESP_LOGI(TAG, "No valid persistent state found");
  }

  // Allocated after the pairing, so that the pairing keeps its place in flash.
  this->mode_pref_ = global_preferences->make_preference<DucoboxSavedMode>(fnv1_hash("ducobox_mode"), true);
  DucoboxSavedMode saved{};
  if (this->device_state_ == DucoDeviceState::INITIALIZED && this->mode_pref_.load(&saved)) {
    this->restore_mode_(saved);
  }
}

void DucoboxComponent::restore_mode_(const DucoboxSavedMode &saved) {
  switch (saved.mode) {
    case VentilationMode::VENT_AUTO:
    case VentilationMode::VENT_LOW:
    case VentilationMode::VENT_MIDDLE:
    case VentilationMode::VENT_HIGH:
    case VentilationMode::VENT_NOT_HOME:
      this->current_ventilation_mode_ = saved.mode;
      this->permanent_ventilation_mode_ = saved.permanent;
      ESP_LOGI(TAG, "Restored last known ventilation mode: %u (permanent: %s)", static_cast<uint8_t>(saved.mode),
               saved.permanent ? "yes" : "no");
      break;
    default:
      break;
  }
}

void DucoboxComponent::save_mode_() {
  // Written to flash by the preferences component's periodic sync.
  DucoboxSavedMode saved{};
  saved.mode = this->current_ventilation_mode_;
  saved.permanent = this->permanent_ventilation_mode_;
  this->mode_pref_.save(&saved);
}

void DucoboxComponent::save_preferences_() {
  DucoboxPersistentState state{};
  state.network_id = this->network_id_;
  state.device_address = this->device_address_;
  state.valid = (this->device_state_ == DucoDeviceState::INITIALIZED);

  if (!this->pref_.save(&state) || !global_preferences->sync()) {
    ESP_LOGW(TAG, "Failed to save persistent state");
  }
}

void DucoboxComponent::on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) {
  if (packet.size() < 9 || packet.size() > MAX_PACKET_SIZE) {
    ESP_LOGD(TAG, "Invalid packet size (%u bytes)", static_cast<unsigned>(packet.size()));
    return;
  }

  this->messages_received_++;
  this->last_rssi_ = rssi;
  this->last_lqi_ = lqi;

  // Find free inbox slot
  size_t inbox_index = this->get_inbox_free_spot_();
  if (inbox_index >= INBOX_SIZE) {
    ESP_LOGW(TAG, "No free inbox slot, dropping packet");
    return;
  }

  // Parse packet into inbox
  if (!this->parse_packet_(packet, rssi, lqi, inbox_index)) {
    return;
  }

  ESP_LOGD(TAG, "Received packet: type=%02X, src=%u, dst=%u, counter=%u",
           this->inbox_[inbox_index].message_type,
           this->inbox_[inbox_index].source_address,
           this->inbox_[inbox_index].destination_address,
           this->inbox_[inbox_index].counter);
}

bool DucoboxComponent::parse_packet_(const std::vector<uint8_t> &packet, float rssi, uint8_t lqi, size_t inbox_index) {
  // The transport supplies only the payload, without length or radio status bytes.
  // Header: type, network ID (4), packed addresses/counter (3), sender RSSI.
  constexpr size_t offset = 0;
  if (inbox_index >= INBOX_SIZE || packet.size() < 9 || packet.size() > MAX_PACKET_SIZE ||
      packet.size() - 9 > MAX_PACKET_DATA_SIZE || !std::isfinite(rssi)) {
    return false;
  }

  auto &msg = this->inbox_[inbox_index];

  msg.message_type = packet[offset + 0];
  msg.network_id[0] = packet[offset + 1];
  msg.network_id[1] = packet[offset + 2];
  msg.network_id[2] = packet[offset + 3];
  msg.network_id[3] = packet[offset + 4];
  msg.source_address = (packet[offset + 5] >> 3);
  msg.destination_address = ((packet[offset + 5] & 0x07) << 2) | (packet[offset + 6] >> 6);
  msg.original_source_address = (packet[offset + 6] & 0x3E) >> 1;
  msg.original_destination_address = ((packet[offset + 6] & 0x01) << 4) | (packet[offset + 7] >> 4);
  msg.counter = packet[offset + 7] & 0x0F;
  msg.rssi_sender = packet[offset + 8];

  // Copy data
  msg.data.fill(0);
  msg.data_length = packet.size() - 9;
  for (size_t i = 0; i < msg.data_length; i++) {
    msg.data[i] = packet[offset + 9 + i];
  }

  // CC1101 RSSI is a signed half-dBm value with a -74 dBm offset.
  const float raw_rssi = std::max(-128.0f, std::min(127.0f, std::round((rssi + 74.0f) * 2.0f)));
  msg.rssi = static_cast<uint8_t>(static_cast<int>(raw_rssi));
  msg.lqi = lqi;
  msg.length = packet.size();
  msg.time_received = millis();
  msg.message_processed = false;

  return true;
}

std::vector<uint8_t> DucoboxComponent::encode_packet_(const OutboxMessage &msg) {
  std::vector<uint8_t> packet;

  if (msg.data_length > MAX_PACKET_DATA_SIZE || 9 + msg.data_length > MAX_PACKET_SIZE ||
      msg.source_address > 31 || msg.destination_address > 31 ||
      msg.original_source_address > 31 || msg.original_destination_address > 31 || msg.counter > 15) {
    return packet;
  }
  packet.reserve(9 + msg.data_length);

  // Message type
  packet.push_back(msg.message_type);

  // Network ID
  packet.push_back(msg.network_id[0]);
  packet.push_back(msg.network_id[1]);
  packet.push_back(msg.network_id[2]);
  packet.push_back(msg.network_id[3]);

  // Addresses (bit-packed)
  packet.push_back((msg.source_address << 3) | (msg.destination_address >> 2));
  packet.push_back((msg.destination_address << 6) | (msg.original_source_address << 1) |
                   (msg.original_destination_address >> 4));
  packet.push_back((msg.original_destination_address << 4) | msg.counter);

  // RSSI
  packet.push_back(msg.rssi);

  // Data
  for (size_t i = 0; i < msg.data_length; i++) {
    packet.push_back(msg.data[i]);
  }

  return packet;
}

void DucoboxComponent::process_new_messages_() {
  for (size_t i = 0; i < INBOX_SIZE; i++) {
    if (!this->inbox_[i].message_processed) {
      this->process_message_(i);
    }
  }
}

void DucoboxComponent::process_message_(size_t inbox_index) {
  if (inbox_index >= INBOX_SIZE) {
    return;
  }
  auto &msg = this->inbox_[inbox_index];
  // Claim the inbox slot even when rejecting a malformed message.
  msg.message_processed = true;
  if (msg.data_length > MAX_PACKET_DATA_SIZE) {
    return;
  }
  if (msg.message_type == DUCO_MSG_NETWORK && msg.data_length < 1) {
    return;
  }
  if (msg.message_type == DUCO_MSG_MESSAGE) {
    if (msg.data_length < 2) {
      return;
    }
    size_t command_start = 2;
    for (uint8_t command_number = 0; command_number < 4; command_number++) {
      const uint8_t command_length = this->get_command_length_(msg.data[0], msg.data[1], command_number);
      if (command_start + command_length > msg.data_length) {
        return;
      }
      if (command_length != 0) {
        const uint8_t command = msg.data[command_start];
        if ((command == 0x12 && command_length < 2) || (command == 0x40 && command_length < 3)) {
          return;
        }
      }
      command_start += command_length;
    }
    if (command_start != msg.data_length) {
      return;
    }
  }

  // JOIN4 is addressed to zero, including retries after we acquired an address.
  if (msg.message_type == DUCO_MSG_JOIN4 && this->matching_network_id_(msg.network_id) &&
      this->join_packet_valid_network_id_(inbox_index) && msg.data_length >= 6 &&
      msg.data[4] >= 2 && msg.data[4] <= 31) {
    if (this->device_state_ == DucoDeviceState::JOIN3) {
      this->process_join4_packet_(inbox_index);
    } else if ((this->device_state_ == DucoDeviceState::JOIN_SUCCESSFUL ||
                this->device_state_ == DucoDeviceState::INITIALIZED) && msg.data[4] == this->device_address_) {
      this->send_ack_(inbox_index);
    }
    return;
  }

  if (this->device_state_ == DucoDeviceState::JOIN1) {
    if (msg.message_type == DUCO_MSG_JOIN2) {
      this->process_join2_packet_(inbox_index);
    }
    return;
  }

  if (this->device_state_ != DucoDeviceState::INITIALIZED &&
      this->device_state_ != DucoDeviceState::DISJOIN_WAITING_FOR_ACK &&
      this->device_state_ != DucoDeviceState::DISJOIN_WAITING_FOR_CONFIRMATION) {
    return;
  }
  if (this->device_state_ != DucoDeviceState::INITIALIZED &&
      (msg.message_type == DUCO_MSG_NETWORK || msg.message_type == DUCO_MSG_MESSAGE)) {
    return;
  }

  // Check if network ID matches our network
  if (this->matching_network_id_(msg.network_id)) {
    // Handle broadcast network messages
    if (msg.destination_address == 0x00 && msg.source_address == 0x01 &&
        msg.message_type == DUCO_MSG_NETWORK) {
      ESP_LOGD(TAG, "Received network broadcast");
      this->process_network_packet_(inbox_index);
    }
    // Handle messages addressed to us
    else if (msg.destination_address == this->device_address_) {
      if (msg.original_destination_address == this->device_address_) {
        switch (msg.message_type) {
          case DUCO_MSG_NETWORK:
            ESP_LOGD(TAG, "Received addressed network message");
            this->send_ack_(inbox_index);
            this->process_network_packet_(inbox_index);
            break;

          case DUCO_MSG_ACK:
            ESP_LOGD(TAG, "Received ACK");
            this->process_received_ack_(inbox_index);
            break;

          case DUCO_MSG_MESSAGE:
            ESP_LOGD(TAG, "Received message");
            this->send_ack_(inbox_index);
            this->parse_message_command_(inbox_index);
            break;

          case DUCO_MSG_JOIN4:
            ESP_LOGD(TAG, "Received JOIN4");
            if (this->device_state_ == DucoDeviceState::DISJOIN_WAITING_FOR_CONFIRMATION) {
              this->finish_disjoin_(inbox_index);
            }
            break;

          default:
            ESP_LOGD(TAG, "Unknown message type: 0x%02X", msg.message_type);
            break;
        }
      }
    }
    // The Ducobox reports a mode change only to the panel that requested it, so listen in on those.
    else if (msg.source_address == 0x01 && msg.message_type == DUCO_MSG_MESSAGE) {
      this->process_overheard_message_(inbox_index);
    }
  }
  msg.message_processed = true;
}

void DucoboxComponent::process_network_packet_(size_t inbox_index) {
  auto &msg = this->inbox_[inbox_index];

  if (this->device_state_ != DucoDeviceState::INITIALIZED || msg.data_length < 1) {
    return;
  }

  // First data byte indicates installer mode status
  if (msg.data_length > 0) {
    switch (msg.data[0]) {
      case 0x00:
        if (this->installer_mode_active_) {
          ESP_LOGI(TAG, "Installer mode deactivated");
          this->installer_mode_active_ = false;
          this->notify_state_change_();
        }
        break;
      case 0x01:
        if (!this->installer_mode_active_) {
          ESP_LOGI(TAG, "Installer mode activated");
          this->installer_mode_active_ = true;
          this->notify_state_change_();
        }
        break;
      default:
        ESP_LOGD(TAG, "Network message for specific node: %u", msg.data[0]);
        break;
    }
  }

  // Repeat the network message (as required by Duco protocol)
  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for network repeat");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  auto &out_msg = this->outbox_[outbox_index];

  out_msg.data[0] = msg.data[0];
  out_msg.data_length = 1;
  out_msg.message_type = DUCO_MSG_NETWORK;

  this->prefill_packet_(out_msg, 0x00, msg.original_source_address, msg.original_destination_address);
  out_msg.counter = msg.counter;
  out_msg.rssi = this->convert_rssi_(msg.rssi);

  this->send_outbox_message_(outbox_index);
}

void DucoboxComponent::process_received_ack_(size_t inbox_index) {
  auto &in_msg = this->inbox_[inbox_index];

  for (size_t i = 0; i < OUTBOX_SIZE; i++) {
    auto &out_msg = this->outbox_[i];
    if (out_msg.has_sent && out_msg.wait_for_ack && !out_msg.ack_received) {
      if (out_msg.counter == in_msg.counter && out_msg.destination_address == in_msg.source_address &&
          out_msg.original_destination_address == in_msg.original_source_address &&
          out_msg.original_source_address == in_msg.original_destination_address &&
          out_msg.network_id == in_msg.network_id) {
        out_msg.ack_received = true;
        ESP_LOGD(TAG, "ACK received for outbox %u", i);

        if (this->mode_request_.state == ModeRequest::State::IN_FLIGHT && this->mode_request_.outbox_index == i) {
          this->mode_request_.state = ModeRequest::State::IDLE;
          this->set_mode_request_failed_(false);
        }

        // Handle disjoin state transition
        if (this->device_state_ == DucoDeviceState::DISJOIN_WAITING_FOR_ACK &&
            out_msg.message_type == DUCO_MSG_MESSAGE && out_msg.data_length == 3 && out_msg.data[2] == 0x3B) {
          this->device_state_ = DucoDeviceState::DISJOIN_WAITING_FOR_CONFIRMATION;
          this->notify_state_change_();
        }
        return;
      }
    }
  }

  ESP_LOGD(TAG, "Received ACK but no matching message found");
}

void DucoboxComponent::check_for_ack_() {
  uint32_t now = millis();

  for (size_t i = 0; i < OUTBOX_SIZE; i++) {
    auto &msg = this->outbox_[i];

    if (msg.has_sent && msg.wait_for_ack && !msg.ack_received) {
      if (now - msg.ack_timer >= ACK_TIMEOUT_MS) {
        if (msg.send_retries < MAX_SEND_RETRIES) {
          ESP_LOGD(TAG, "Retrying message (attempt %u)", msg.send_retries + 1);
          msg.send_retries++;
          msg.ack_timer = now;
          this->send_outbox_message_(i);
        } else {
          ESP_LOGW(TAG, "Message failed after %u retries", MAX_SEND_RETRIES);
          msg.wait_for_ack = false;
        }
      }
    }
  }
}

bool DucoboxComponent::send_ack_(size_t inbox_index) {
  auto &in_msg = this->inbox_[inbox_index];

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for ACK");
    return false;
  }

  this->reset_outbox_message_(outbox_index);
  auto &out_msg = this->outbox_[outbox_index];

  out_msg.message_type = DUCO_MSG_ACK;
  out_msg.data_length = 0;

  // A broadcast assignment has original destination zero. The newly assigned
  // battery endpoint nevertheless identifies itself in the ACK, as captured.
  const uint8_t original_source = this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY
                                      ? this->device_address_ : in_msg.original_destination_address;
  this->prefill_packet_(out_msg, in_msg.source_address, original_source, in_msg.original_source_address);
  out_msg.counter = in_msg.counter;

  const bool sent = this->send_outbox_message_(outbox_index);
  if (sent) ESP_LOGD(TAG, "Sent ACK for inbox %u", inbox_index);
  return sent;
}

void DucoboxComponent::process_overheard_message_(size_t inbox_index) {
  auto &msg = this->inbox_[inbox_index];
  if (msg.data_length < 2) {
    return;
  }

  // Only update our state: the addressed device is the one that must ACK and respond.
  uint8_t start_byte = 2;
  for (uint8_t cmd_num = 0; cmd_num < 4; cmd_num++) {
    uint8_t cmd_length = this->get_command_length_(msg.data[0], msg.data[1], cmd_num);
    if (cmd_length == 0) {
      continue;
    }
    if (start_byte + cmd_length > msg.data_length) {
      return;
    }
    if (msg.data[start_byte] == 0x12) {
      this->process_new_ventilation_mode_(inbox_index, cmd_num, start_byte);
    }
    start_byte += cmd_length;
  }
}

void DucoboxComponent::parse_message_command_(size_t inbox_index) {
  auto &in_msg = this->inbox_[inbox_index];
  if (this->device_state_ != DucoDeviceState::INITIALIZED || in_msg.data_length < 2) {
    return;
  }

  // Parse command length bytes to find individual commands
  uint8_t start_byte = 2;  // Skip command length bytes (data[0] and data[1])

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for response");
    return;
  }
  this->reset_outbox_message_(outbox_index);
  auto &out_msg = this->outbox_[outbox_index];
  bool need_response = false;
  uint8_t response_number = 0;

  for (uint8_t cmd_num = 0; cmd_num < 4; cmd_num++) {
    uint8_t cmd_length = this->get_command_length_(in_msg.data[0], in_msg.data[1], cmd_num);

    if (cmd_length > 0 && start_byte + cmd_length <= in_msg.data_length) {
      uint8_t command = in_msg.data[start_byte];

      if ((command == 0x12 && cmd_length < 2) || (command == 0x40 && cmd_length < 3)) {
        out_msg.has_sent = true;
        return;
      }
      switch (command) {
        case 0x12:  // Ventilation mode change confirmation
          ESP_LOGD(TAG, "Received ventilation mode change command");
          if (out_msg.data_length + 6 <= MAX_PACKET_DATA_SIZE &&
              this->process_new_ventilation_mode_(inbox_index, cmd_num, start_byte)) {
            this->prepare_ventilation_mode_message_(outbox_index, response_number++, this->permanent_ventilation_mode_,
                                                    false, this->current_ventilation_mode_, 0,
                                                    this->temperature_, false, false, 0);
            need_response = true;
          }
          break;

        case 0x40: {  // Parameter request
          if (out_msg.data_length + 5 > MAX_PACKET_DATA_SIZE) {
            break;
          }
          const uint8_t parameter_high = in_msg.data[start_byte + 1];
          const uint8_t parameter = in_msg.data[start_byte + 2];
          uint16_t value = 0;
          // Retain the original gateway identity and protocol constants.
          // Measurements and counters without a real source remain zero.
          if (parameter_high == 0) {
            static const uint8_t device_serial[] = {'V', 'G', 'A', 'T', 'E', 'W', 'A', 'Y', '0', '0', '8', '2'};
            switch (parameter) {
              case 0x00: value = 0x2EFE; break;  // Product ID
              case 0x01: value = 1; break;       // Software version 1.2.0
              case 0x02: value = 2; break;
              case 0x05:
                value = this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY ? 0x0F : 0x11;
                break;
              case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: {
                const size_t serial_index = (parameter - 0x08) * 2;
                value = (device_serial[serial_index + 1] << 8) | device_serial[serial_index];
                break;
              }
              case 0x16: value = 0xC1; break;  // Default radio power
              case 0x89: value = 850; break;   // Original CO2 setpoint
              case 0xA4: value = 1; break;
              default: break;
            }
          }
          this->set_command_length_(out_msg, response_number++, 5);
          out_msg.data[out_msg.data_length++] = 0x41;
          out_msg.data[out_msg.data_length++] = parameter_high;
          out_msg.data[out_msg.data_length++] = parameter;
          out_msg.data[out_msg.data_length++] = value >> 8;
          out_msg.data[out_msg.data_length++] = value & 0xFF;
          need_response = true;
          break;
        }

        default:
          ESP_LOGD(TAG, "Unknown command: 0x%02X", command);
          break;
      }

      start_byte += cmd_length;
    }
  }

  if (need_response && out_msg.data_length > 2) {
    out_msg.message_type = DUCO_MSG_MESSAGE;
    this->prefill_packet_(out_msg, in_msg.source_address,
                          in_msg.original_destination_address, in_msg.original_source_address);
    out_msg.counter = this->update_message_counter_();
    out_msg.wait_for_ack = true;
    this->send_outbox_message_(outbox_index);
  } else {
    // Free up the outbox slot
    out_msg.has_sent = true;
  }
}

bool DucoboxComponent::process_new_ventilation_mode_(size_t inbox_index, uint8_t command_number,
                                                      uint8_t start_byte) {
  auto &msg = this->inbox_[inbox_index];

  if (start_byte + 1 >= msg.data_length ||
      this->get_command_length_(msg.data[0], msg.data[1], command_number) < 2) {
    return false;
  }

  uint8_t mode_byte = msg.data[start_byte + 1];
  auto new_mode = static_cast<VentilationMode>(mode_byte & 0x07);
  if (this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY && (mode_byte & 0x07) == 0x01) {
    new_mode = VentilationMode::VENT_AUTO;
  }
  bool new_permanent = (mode_byte & 0x08) != 0;
  if (new_mode != VentilationMode::VENT_AUTO && new_mode != VentilationMode::VENT_LOW &&
      new_mode != VentilationMode::VENT_MIDDLE && new_mode != VentilationMode::VENT_HIGH &&
      new_mode != VentilationMode::VENT_NOT_HOME) {
    return false;
  }

  if (new_mode != this->current_ventilation_mode_ || new_permanent != this->permanent_ventilation_mode_) {
    ESP_LOGI(TAG, "Ventilation mode changed: %u (permanent: %s)",
             static_cast<uint8_t>(new_mode), new_permanent ? "yes" : "no");
    this->current_ventilation_mode_ = new_mode;
    this->permanent_ventilation_mode_ = new_permanent;
    this->save_mode_();
    const auto &request = this->mode_request_;
    if (request.state != ModeRequest::State::IDLE &&
        !(request.has_replaced && new_mode == request.replaced_mode && new_permanent == request.replaced_permanent)) {
      // Either our request arrived but its ACK was lost, or someone chose another mode.
      ESP_LOGD(TAG, "Ventilation mode request settled by mode change");
      this->stop_mode_request_();
      this->mode_request_failed_ = false;
    }
    this->notify_state_change_();
    return true;
  }

  return false;
}

// Join sequence implementation
void DucoboxComponent::start_join() {
  if (this->device_state_ == DucoDeviceState::INITIALIZED ||
      this->cc1101_ == nullptr || this->cc1101_->is_failed()) {
    return;
  }
  ESP_LOGI(TAG, "Starting join sequence");

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for join");
    return;
  }

  this->network_id_.fill(0);
  this->device_address_ = 0;
  for (auto &out_msg : this->outbox_) {
    out_msg.has_sent = true;
    out_msg.wait_for_ack = false;
  }
  this->device_state_ = DucoDeviceState::JOIN1;
  this->notify_state_change_();
  this->reset_outbox_message_(outbox_index);
  auto &msg = this->outbox_[outbox_index];

  msg.message_type = DUCO_MSG_JOIN1;
  msg.source_address = 0x01;
  msg.destination_address = 0x00;
  msg.original_source_address = 0x01;
  msg.original_destination_address = 0x00;
  msg.counter = this->message_counter_;
  msg.network_id = JOIN_NETWORK_ID;
  if (this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY) {
    msg.data[0] = 0x08;
    msg.data_length = 1;
  } else {
    msg.data[0] = 0x00;  // Command length bytes
    msg.data[1] = 0x00;
    msg.data[2] = 0x0C;  // Device type indicator
    msg.data_length = 3;
  }

  if (this->send_outbox_message_(outbox_index)) {
    ESP_LOGI(TAG, "JOIN1 transmitted, waiting for JOIN2");
  } else {
    this->device_state_ = DucoDeviceState::NOT_INITIALIZED;
    this->notify_state_change_();
    ESP_LOGW(TAG, "JOIN1 transmission failed; no automatic retry");
  }
}

void DucoboxComponent::process_join2_packet_(size_t inbox_index) {
  if (this->join_packet_valid_network_id_(inbox_index)) {
    ESP_LOGI(TAG, "Valid JOIN2 received");
    this->send_join3_packet_(inbox_index);
  } else {
    ESP_LOGW(TAG, "Invalid JOIN2 packet");
  }
}

bool DucoboxComponent::join_packet_valid_network_id_(size_t inbox_index) {
  auto &msg = this->inbox_[inbox_index];

  if (msg.source_address != 0x01 || msg.destination_address != 0x00) {
    return false;
  }

  // Check if our join network ID is in the data
  for (size_t i = 0; i < 4; i++) {
    if (i >= msg.data_length || msg.data[i] != JOIN_NETWORK_ID[i]) {
      return false;
    }
  }

  return true;
}

void DucoboxComponent::send_join3_packet_(size_t inbox_index) {
  auto &in_msg = this->inbox_[inbox_index];

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for JOIN3");
    return;
  }

  this->network_id_ = in_msg.network_id;
  this->reset_outbox_message_(outbox_index);
  auto &msg = this->outbox_[outbox_index];

  msg.source_address = 0x00;
  msg.destination_address = 0x01;
  msg.original_source_address = 0x00;
  msg.original_destination_address = 0x01;
  msg.message_type = DUCO_MSG_JOIN3;
  msg.network_id = this->network_id_;
  // Battery captures use different counters; retain the legacy fixed counter only for CO2.
  msg.counter = this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY ? this->update_message_counter_() : 0x0D;

  // Include our join network ID
  for (size_t i = 0; i < 4; i++) {
    msg.data[i] = JOIN_NETWORK_ID[i];
  }
  msg.data[4] = this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY ? 0x08 : 0x0C;
  msg.data_length = 5;

  if (this->send_outbox_message_(outbox_index)) {
    this->device_state_ = DucoDeviceState::JOIN3;
    this->notify_state_change_();
    ESP_LOGI(TAG, "JOIN3 transmitted, waiting for JOIN4");
  } else {
    this->device_state_ = DucoDeviceState::NOT_INITIALIZED;
    this->notify_state_change_();
    ESP_LOGW(TAG, "JOIN3 transmission failed; no automatic retry");
  }
}

void DucoboxComponent::process_join4_packet_(size_t inbox_index) {
  auto &msg = this->inbox_[inbox_index];

  if (!this->matching_network_id_(msg.network_id)) {
    ESP_LOGW(TAG, "JOIN4 has wrong network ID");
    return;
  }

  if (!this->join_packet_valid_network_id_(inbox_index)) {
    ESP_LOGW(TAG, "JOIN4 invalid - join network ID not found");
    return;
  }

  this->send_join4_finish_packet_(inbox_index);
}

void DucoboxComponent::send_join4_finish_packet_(size_t inbox_index) {
  auto &in_msg = this->inbox_[inbox_index];

  // Extract our new device address from JOIN4 data
  if (in_msg.data_length < 6 || in_msg.data[4] < 2 || in_msg.data[4] > 31) {
    ESP_LOGW(TAG, "JOIN4 data too short");
    return;
  }

  this->device_address_ = in_msg.data[4];
  this->device_state_ = DucoDeviceState::JOIN4;

  ESP_LOGI(TAG, "New device address: %u", this->device_address_);

  // Do not persist a completed enrollment unless the assignment ACK was sent.
  if (!this->send_ack_(inbox_index)) {
    this->device_state_ = DucoDeviceState::JOIN3;
    ESP_LOGW(TAG, "Assignment ACK failed; waiting for the master to repeat JOIN4");
    return;
  }

  this->device_state_ = DucoDeviceState::JOIN_SUCCESSFUL;
  this->notify_state_change_();
}

void DucoboxComponent::start_disjoin() {
  if (this->device_state_ != DucoDeviceState::INITIALIZED || this->cc1101_ == nullptr) {
    return;
  }
  ESP_LOGI(TAG, "Starting disjoin");

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for disjoin");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  auto &msg = this->outbox_[outbox_index];

  msg.message_type = DUCO_MSG_MESSAGE;
  this->set_command_length_(msg, 0, 1);
  msg.data[2] = 0x3B;  // Disjoin command
  msg.data_length = 3;

  this->prefill_packet_(msg, 0x01);  // To Ducobox
  msg.counter = this->update_message_counter_();
  msg.wait_for_ack = true;

  this->device_state_ = DucoDeviceState::DISJOIN_WAITING_FOR_ACK;
  this->notify_state_change_();
  this->send_outbox_message_(outbox_index);
  ESP_LOGI(TAG, "Disjoin packet sent");
}

void DucoboxComponent::finish_disjoin_(size_t inbox_index) {
  auto &msg = this->inbox_[inbox_index];

  if (this->matching_network_id_(msg.network_id) && msg.destination_address == this->device_address_ &&
      msg.source_address == 0x01 && this->device_state_ == DucoDeviceState::DISJOIN_WAITING_FOR_CONFIRMATION) {
    this->send_ack_(inbox_index);

    for (auto &out_msg : this->outbox_) {
      out_msg.has_sent = true;
      out_msg.wait_for_ack = false;
    }

    // Clear network ID and device address
    this->network_id_.fill(0);
    this->device_address_ = 0;
    this->device_state_ = DucoDeviceState::DISJOINTED;
    this->notify_state_change_();

    ESP_LOGI(TAG, "Disjoin finished");
  }
}

// Ventilation control
void DucoboxComponent::send_ventilation_mode(VentilationMode mode, bool permanent) {
  if (this->device_state_ != DucoDeviceState::INITIALIZED ||
      (mode != VentilationMode::VENT_AUTO && mode != VentilationMode::VENT_LOW &&
       mode != VentilationMode::VENT_MIDDLE && mode != VentilationMode::VENT_HIGH &&
       mode != VentilationMode::VENT_NOT_HOME)) {
    return;
  }
  ESP_LOGI(TAG, "Requesting ventilation mode: %u (permanent: %s)",
           static_cast<uint8_t>(mode), permanent ? "yes" : "no");

  const ModeRequest previous = this->mode_request_;
  this->stop_mode_request_();
  this->mode_request_ = ModeRequest{};
  this->mode_request_.mode = mode;
  this->mode_request_.permanent = permanent;
  if (previous.state != ModeRequest::State::IDLE && (previous.mode != mode || previous.permanent != permanent)) {
    this->mode_request_.has_replaced = true;
    this->mode_request_.replaced_mode = previous.mode;
    this->mode_request_.replaced_permanent = previous.permanent;
  }
  this->send_mode_request_();
}

void DucoboxComponent::send_mode_request_() {
  auto &request = this->mode_request_;
  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for ventilation mode");
    this->mode_request_round_failed_();
    return;
  }

  this->reset_outbox_message_(outbox_index);
  this->prepare_ventilation_mode_message_(outbox_index, 0, request.permanent, true, request.mode, 0,
                                          this->temperature_, false, false, 1);

  auto &msg = this->outbox_[outbox_index];
  this->prefill_packet_(msg, 0x01);  // To Ducobox
  msg.counter = this->update_message_counter_();
  msg.wait_for_ack = true;

  request.state = ModeRequest::State::IN_FLIGHT;
  request.outbox_index = outbox_index;
  this->send_outbox_message_(outbox_index);
}

void DucoboxComponent::update_mode_request_() {
  auto &request = this->mode_request_;
  if (request.state == ModeRequest::State::IDLE) {
    return;
  }
  if (this->device_state_ != DucoDeviceState::INITIALIZED) {
    this->stop_mode_request_();
    return;
  }
  if (request.state == ModeRequest::State::IN_FLIGHT) {
    const auto &msg = this->outbox_[request.outbox_index];
    if (!msg.wait_for_ack && !msg.ack_received) {  // Retries exhausted or transmit error.
      this->mode_request_round_failed_();
    }
    return;
  }
  if (millis() - request.wait_started >= MODE_REQUEST_DELAYS_MS[request.failed_rounds - 1]) {
    ESP_LOGD(TAG, "Repeating ventilation mode request (round %u)", request.failed_rounds + 1);
    this->send_mode_request_();
  }
}

void DucoboxComponent::mode_request_round_failed_() {
  auto &request = this->mode_request_;
  request.failed_rounds++;
  if (request.failed_rounds > std::size(MODE_REQUEST_DELAYS_MS)) {
    ESP_LOGW(TAG, "Ventilation mode request not acknowledged, giving up");
    request.state = ModeRequest::State::IDLE;
    this->set_mode_request_failed_(true);
    return;
  }
  request.state = ModeRequest::State::WAITING;
  request.wait_started = millis();
}

void DucoboxComponent::stop_mode_request_() {
  auto &request = this->mode_request_;
  if (request.state == ModeRequest::State::IN_FLIGHT) {
    this->outbox_[request.outbox_index].wait_for_ack = false;
  }
  request.state = ModeRequest::State::IDLE;
}

void DucoboxComponent::set_mode_request_failed_(bool failed) {
  if (this->mode_request_failed_ != failed) {
    this->mode_request_failed_ = failed;
    this->notify_state_change_();
  }
}

void DucoboxComponent::send_ventilation_mode_with_percentage(uint8_t percentage) {
  if (this->device_state_ != DucoDeviceState::INITIALIZED || percentage > 100) {
    return;
  }
  ESP_LOGI(TAG, "Requesting ventilation override: %u%%", percentage);
  this->stop_mode_request_();

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for ventilation percentage");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  this->prepare_ventilation_mode_message_(outbox_index, 0, false, true,
                                          this->current_ventilation_mode_, percentage,
                                          this->temperature_, false, false, 1);

  auto &msg = this->outbox_[outbox_index];
  this->prefill_packet_(msg, 0x01);
  msg.counter = this->update_message_counter_();
  msg.wait_for_ack = true;

  this->send_outbox_message_(outbox_index);
}

void DucoboxComponent::send_subscribe_message() {
  if (this->device_state_ != DucoDeviceState::INITIALIZED) {
    return;
  }
  ESP_LOGD(TAG, "Sending subscribe message");

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for subscribe");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  this->prepare_ventilation_mode_message_(outbox_index, 0, false, false, VentilationMode::VENT_AUTO,
                                          0, this->temperature_, true, false, 0);

  auto &msg = this->outbox_[outbox_index];
  this->prefill_packet_(msg, 0x01);
  msg.counter = this->update_message_counter_();
  msg.wait_for_ack = true;

  this->send_outbox_message_(outbox_index);
}

void DucoboxComponent::enable_installer_mode() {
  if (this->device_state_ != DucoDeviceState::INITIALIZED) {
    return;
  }
  ESP_LOGI(TAG, "Enabling installer mode");

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for installer mode");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  this->prepare_ventilation_mode_message_(outbox_index, 0, this->permanent_ventilation_mode_,
                                          false, this->current_ventilation_mode_, 0,
                                          this->temperature_, false, true, 0);

  auto &msg = this->outbox_[outbox_index];
  this->prefill_packet_(msg, 0x01);
  msg.counter = this->update_message_counter_();
  msg.wait_for_ack = true;

  this->send_outbox_message_(outbox_index);
}

void DucoboxComponent::disable_installer_mode() {
  if (this->device_state_ != DucoDeviceState::INITIALIZED) {
    return;
  }
  ESP_LOGI(TAG, "Disabling installer mode");

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for disable installer mode");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  auto &msg = this->outbox_[outbox_index];

  msg.message_type = DUCO_MSG_NETWORK;
  msg.data[0] = 0x00;  // Disable installer mode
  msg.data_length = 1;

  this->prefill_packet_(msg, 0x01);
  msg.counter = this->update_message_counter_();
  msg.wait_for_ack = true;

  this->send_outbox_message_(outbox_index);
}

void DucoboxComponent::set_temperature(int temperature) {
  if (temperature >= 100 && temperature <= 355) {
    this->temperature_ = temperature;
  } else {
    ESP_LOGW(TAG, "Temperature out of range: %d (must be 100-355)", temperature);
  }
}

void DucoboxComponent::prepare_ventilation_mode_message_(size_t outbox_index, uint8_t command_number,
                                                          bool set_permanent, bool set_ventilation_mode,
                                                          VentilationMode mode, uint8_t percentage,
                                                          int temp, bool subscribe,
                                                          bool activate_installer_mode, uint8_t button_presses) {
  if (outbox_index >= OUTBOX_SIZE || command_number >= 4 ||
      this->outbox_[outbox_index].data_length + 6 > MAX_PACKET_DATA_SIZE) {
    return;
  }
  auto &msg = this->outbox_[outbox_index];

  uint8_t permanent_bit = set_permanent ? 0x20 : 0x00;
  uint8_t installer_bit = activate_installer_mode ? 0x10 : 0x00;
  uint8_t set_mode_bit = set_ventilation_mode ? 0x08 : 0x00;
  uint8_t subscribe_byte = subscribe ? 0xFF : 0x00;

  // Button mapping
  uint8_t pressed_button = 0x00;
  switch (mode) {
    case VentilationMode::VENT_AUTO:
      pressed_button = 0x00;
      break;
    case VentilationMode::VENT_LOW:
      pressed_button = 0x01;
      break;
    case VentilationMode::VENT_MIDDLE:
      pressed_button = 0x02;
      break;
    case VentilationMode::VENT_HIGH:
      pressed_button = 0x03;
      break;
    case VentilationMode::VENT_NOT_HOME:
      pressed_button = 0x01;
      break;
  }

  msg.message_type = DUCO_MSG_MESSAGE;
  this->set_command_length_(msg, command_number, 6);

  msg.data[msg.data_length++] = 0x22;  // Ventilation mode change command
  msg.data[msg.data_length++] = percentage;
  const uint8_t wire_mode = this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY &&
                                    mode == VentilationMode::VENT_AUTO
                                ? 0x01
                                : static_cast<uint8_t>(mode);
  msg.data[msg.data_length++] = permanent_bit | installer_bit | set_mode_bit | wire_mode;
  msg.data[msg.data_length++] = static_cast<uint8_t>(temp - 100);
  msg.data[msg.data_length++] = subscribe_byte;

  if (set_ventilation_mode) {
    msg.data[msg.data_length++] = (button_presses << 3) | (set_permanent ? 0x04 : 0x00) | pressed_button;
  } else {
    msg.data[msg.data_length++] = 0x00;
  }
}

// Helper methods
size_t DucoboxComponent::get_outbox_free_spot_() {
  for (size_t i = 0; i < OUTBOX_SIZE; i++) {
    if (this->outbox_[i].has_sent) {
      if (!this->outbox_[i].wait_for_ack || this->outbox_[i].ack_received) {
        return i;
      }
    }
  }
  return OUTBOX_SIZE;  // No free slot
}

size_t DucoboxComponent::get_inbox_free_spot_() {
  for (size_t i = 0; i < INBOX_SIZE; i++) {
    if (this->inbox_[i].message_processed) {
      return i;
    }
  }
  return INBOX_SIZE;  // No free slot
}

void DucoboxComponent::reset_outbox_message_(size_t index) {
  auto &msg = this->outbox_[index];
  msg.message_type = 0;
  msg.network_id.fill(0);
  msg.source_address = 0;
  msg.destination_address = 0;
  msg.original_source_address = 0;
  msg.original_destination_address = 0;
  msg.counter = 0;
  msg.rssi = 0;
  msg.data.fill(0);
  msg.data_length = 2;  // Reserve space for command length bytes
  msg.has_sent = false;
  msg.wait_for_ack = false;
  msg.ack_received = false;
  msg.ack_timer = 0;
  msg.send_retries = 0;
}

bool DucoboxComponent::send_outbox_message_(size_t outbox_index) {
  if (outbox_index >= OUTBOX_SIZE) {
    return false;
  }
  auto &msg = this->outbox_[outbox_index];

  if (this->enrollment_profile_ == EnrollmentProfile::RF_BATTERY) {
    msg.rssi = 0xFF;
  }
  auto packet = this->encode_packet_(msg);
  if (this->cc1101_ == nullptr || packet.empty()) {
    msg.has_sent = true;
    msg.wait_for_ack = false;
    ESP_LOGW(TAG, "Cannot transmit packet: missing transport or invalid payload");
    return false;
  }
  auto result = this->cc1101_->transmit_packet(packet);

  if (result == RadioError::NONE) {
    msg.has_sent = true;
    if (msg.wait_for_ack) {
      msg.ack_timer = millis();
    }
    this->messages_sent_++;
    return true;
  } else {
    msg.has_sent = true;
    msg.wait_for_ack = false;
    ESP_LOGW(TAG, "Failed to transmit packet: %d", static_cast<int>(result));
    return false;
  }
}

void DucoboxComponent::prefill_packet_(OutboxMessage &msg, uint8_t destination_address) {
  this->prefill_packet_(msg, destination_address, this->device_address_, destination_address);
}

void DucoboxComponent::prefill_packet_(OutboxMessage &msg, uint8_t destination_address,
                                       uint8_t original_source, uint8_t original_dest) {
  msg.source_address = this->device_address_;
  msg.destination_address = destination_address;
  msg.original_source_address = original_source;
  msg.original_destination_address = original_dest;
  msg.network_id = this->network_id_;
}

uint8_t DucoboxComponent::update_message_counter_() {
  this->message_counter_++;
  if (this->message_counter_ > 15) {
    this->message_counter_ = 1;
  }
  return this->message_counter_;
}

void DucoboxComponent::set_command_length_(OutboxMessage &msg, uint8_t command_number, uint8_t command_length) {
  if (command_number >= 4 || command_length > 15) {
    return;
  }
  uint8_t byte_index = (command_number > 1) ? 1 : 0;
  uint8_t shift = ((command_number % 2) == 0) ? 4 : 0;
  uint8_t mask = 0x0F << shift;

  msg.data[byte_index] = (msg.data[byte_index] & ~mask) | ((command_length << shift) & mask);
}

uint8_t DucoboxComponent::get_command_length_(uint8_t byte1, uint8_t byte2, uint8_t command_number) {
  if (command_number >= 4) {
    return 0;
  }
  uint8_t byte = (command_number > 1) ? byte2 : byte1;
  if ((command_number % 2) == 0) {
    return byte >> 4;
  }
  return byte & 0x0F;
}

bool DucoboxComponent::matching_network_id_(const std::array<uint8_t, 4> &id) const {
  return this->network_id_ == id;
}

uint8_t DucoboxComponent::convert_rssi_(uint8_t rssi) const {
  if (rssi >= 128) {
    return rssi - 128;
  }
  return rssi + 128;
}

void DucoboxComponent::notify_state_change_() {
  this->state_callback_.call();
}

}  // namespace ducobox
}  // namespace esphome
