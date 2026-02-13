#include "ducobox.h"
#include "esphome/core/log.h"
#include "esphome/core/application.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox";

// ACK timeout and retry settings
static const uint32_t ACK_TIMEOUT_MS = 300;
static const uint8_t MAX_SEND_RETRIES = 3;

void DucoboxComponent::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox...");

  // Register as CC1101 listener
  if (this->cc1101_ != nullptr) {
    this->cc1101_->register_listener(this);
    this->configure_cc1101_();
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

void DucoboxComponent::configure_cc1101_() {
  if (this->cc1101_ == nullptr) {
    return;
  }

  // Configure CC1101 for Duco protocol
  // These settings match the DucoCC1101 configuration
  this->cc1101_->set_frequency(868.326447e6f);  // 868.326447 MHz
  this->cc1101_->set_modulation_type(cc1101::Modulation::MODULATION_GFSK);
  this->cc1101_->set_symbol_rate(38383.5f);  // 38.3835 kBaud
  this->cc1101_->set_fsk_deviation(20630.0f);  // ~20.6 kHz
  this->cc1101_->set_filter_bandwidth(101562.5f);  // 101.5625 kHz
  this->cc1101_->set_sync_mode(cc1101::SyncMode::SYNC_MODE_16_16);
  this->cc1101_->set_sync1(0xD3);
  this->cc1101_->set_sync0(0x91);
  this->cc1101_->set_packet_mode(true);
  this->cc1101_->set_packet_length(MAX_PACKET_SIZE);
  this->cc1101_->set_crc_enable(true);
  this->cc1101_->set_num_preamble(2);  // 4 preamble bytes
  this->cc1101_->set_manchester(false);
  this->cc1101_->set_whitening(false);
  this->cc1101_->set_dc_blocking_filter(true);

  // Start receiving
  this->cc1101_->begin_rx();
}

void DucoboxComponent::loop() {
  // Process incoming messages
  this->process_new_messages_();

  // Check for ACK timeouts and retries
  this->check_for_ack_();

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
  if (this->device_state_ == DucoDeviceState::INITIALIZED) {
    ESP_LOGCONFIG(TAG, "  Device Address: %u", this->device_address_);
    ESP_LOGCONFIG(TAG, "  Network ID: %02X%02X%02X%02X",
                  this->network_id_[0], this->network_id_[1],
                  this->network_id_[2], this->network_id_[3]);
  }
}

void DucoboxComponent::load_preferences_() {
  this->pref_ = global_preferences->make_preference<DucoboxPersistentState>(fnv1_hash("ducobox"));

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
}

void DucoboxComponent::save_preferences_() {
  DucoboxPersistentState state{};
  state.network_id = this->network_id_;
  state.device_address = this->device_address_;
  state.valid = (this->device_state_ == DucoDeviceState::INITIALIZED);

  if (!this->pref_.save(&state)) {
    ESP_LOGW(TAG, "Failed to save persistent state");
  }
}

void DucoboxComponent::on_packet(const std::vector<uint8_t> &packet, float freq_offset, float rssi, uint8_t lqi) {
  if (packet.size() < 8) {
    ESP_LOGD(TAG, "Received packet too short (%u bytes)", packet.size());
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
  // Packet structure (from DucoCC1101):
  // [0]: Length byte (not included in our data - CC1101 strips it in variable length mode)
  // [1]: Message type
  // [2-5]: Network ID
  // [6]: Source address (bits 7-3) | Destination address (bits 2-0, high)
  // [7]: Destination address (bits 7-6) | Original source (bits 5-1) | Original dest (bit 0, high)
  // [8]: Original dest (bits 7-4) | Counter (bits 3-0)
  // [9]: RSSI from sender
  // [10+]: Data

  // Note: The length byte may or may not be included depending on CC1101 configuration
  // We need to check if first byte looks like a valid message type or a length
  size_t offset = 0;

  // If first byte looks like a length, skip it
  if (packet[0] == packet.size() - 1 || packet[0] == packet.size()) {
    offset = 1;
  }

  if (packet.size() < offset + 9) {
    ESP_LOGD(TAG, "Packet too short after length adjustment");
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
  msg.data_length = std::min(packet.size() - offset - 9, MAX_PACKET_DATA_SIZE);
  for (size_t i = 0; i < msg.data_length; i++) {
    msg.data[i] = packet[offset + 9 + i];
  }

  msg.rssi = static_cast<uint8_t>(rssi + 128);  // Convert from dBm
  msg.lqi = lqi;
  msg.length = packet.size();
  msg.time_received = millis();
  msg.message_processed = false;

  return true;
}

std::vector<uint8_t> DucoboxComponent::encode_packet_(const OutboxMessage &msg) {
  std::vector<uint8_t> packet;

  // Length byte
  uint8_t length = 9 + msg.data_length;
  packet.push_back(length);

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
  auto &msg = this->inbox_[inbox_index];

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
            } else if (this->device_state_ == DucoDeviceState::JOIN3) {
              this->process_join4_packet_(inbox_index);
            } else {
              // Duplicate JOIN4 - resend ACK if address matches
              if (msg.data[5] == this->device_address_) {
                this->send_ack_(inbox_index);
              }
            }
            break;

          default:
            ESP_LOGD(TAG, "Unknown message type: 0x%02X", msg.message_type);
            break;
        }
      }
    }
  }
  // Network ID doesn't match - check for join messages
  else {
    if (msg.message_type == DUCO_MSG_JOIN2 && this->device_state_ == DucoDeviceState::JOIN1) {
      ESP_LOGD(TAG, "Received JOIN2");
      this->process_join2_packet_(inbox_index);
    }
  }

  msg.message_processed = true;
}

void DucoboxComponent::process_network_packet_(size_t inbox_index) {
  auto &msg = this->inbox_[inbox_index];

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
      if (out_msg.counter == in_msg.counter) {
        out_msg.ack_received = true;
        ESP_LOGD(TAG, "ACK received for outbox %u", i);

        // Handle disjoin state transition
        if (this->device_state_ == DucoDeviceState::DISJOIN_WAITING_FOR_ACK) {
          this->device_state_ = DucoDeviceState::DISJOIN_WAITING_FOR_CONFIRMATION;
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

void DucoboxComponent::send_ack_(size_t inbox_index) {
  auto &in_msg = this->inbox_[inbox_index];

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for ACK");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  auto &out_msg = this->outbox_[outbox_index];

  out_msg.message_type = DUCO_MSG_ACK;
  out_msg.data_length = 0;

  this->prefill_packet_(out_msg, in_msg.source_address,
                        in_msg.original_destination_address, in_msg.original_source_address);
  out_msg.counter = in_msg.counter;

  this->send_outbox_message_(outbox_index);
  ESP_LOGD(TAG, "Sent ACK for inbox %u", inbox_index);
}

void DucoboxComponent::parse_message_command_(size_t inbox_index) {
  auto &in_msg = this->inbox_[inbox_index];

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

  for (uint8_t cmd_num = 0; cmd_num < 4; cmd_num++) {
    uint8_t cmd_length = this->get_command_length_(in_msg.data[0], in_msg.data[1], cmd_num);

    if (cmd_length > 0 && start_byte + cmd_length <= in_msg.data_length) {
      uint8_t command = in_msg.data[start_byte];

      switch (command) {
        case 0x12:  // Ventilation mode change confirmation
          ESP_LOGD(TAG, "Received ventilation mode change command");
          if (this->process_new_ventilation_mode_(inbox_index, cmd_num, start_byte)) {
            this->prepare_ventilation_mode_message_(outbox_index, cmd_num, this->permanent_ventilation_mode_,
                                                    false, this->current_ventilation_mode_, 0,
                                                    this->temperature_, false, false, 0);
            need_response = true;
          }
          break;

        case 0x40:  // Parameter request
          ESP_LOGD(TAG, "Received parameter request (not implemented)");
          // TODO: Implement parameter response
          break;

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

  if (start_byte + 1 >= msg.data_length) {
    return false;
  }

  uint8_t mode_byte = msg.data[start_byte + 1];
  auto new_mode = static_cast<VentilationMode>(mode_byte & 0x07);
  bool new_permanent = (mode_byte & 0x08) != 0;

  if (new_mode != this->current_ventilation_mode_ || new_permanent != this->permanent_ventilation_mode_) {
    ESP_LOGI(TAG, "Ventilation mode changed: %u (permanent: %s)",
             static_cast<uint8_t>(new_mode), new_permanent ? "yes" : "no");
    this->current_ventilation_mode_ = new_mode;
    this->permanent_ventilation_mode_ = new_permanent;
    this->notify_state_change_();
    return true;
  }

  return false;
}

// Join sequence implementation
void DucoboxComponent::start_join() {
  ESP_LOGI(TAG, "Starting join sequence");

  // Reset network ID and device address
  this->network_id_.fill(0);
  this->device_address_ = 0;

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for join");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  auto &msg = this->outbox_[outbox_index];

  msg.message_type = DUCO_MSG_JOIN1;
  msg.source_address = 0x01;
  msg.destination_address = 0x00;
  msg.original_source_address = 0x01;
  msg.original_destination_address = 0x00;
  msg.counter = this->message_counter_;
  msg.network_id = JOIN_NETWORK_ID;
  msg.data[0] = 0x00;  // Command length bytes
  msg.data[1] = 0x00;
  msg.data[2] = 0x0C;  // Device type indicator
  msg.data_length = 3;

  this->send_outbox_message_(outbox_index);
  this->device_state_ = DucoDeviceState::JOIN1;
  this->notify_state_change_();
  ESP_LOGI(TAG, "JOIN1 packet sent");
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

  // Update our network ID from the JOIN2 response
  this->network_id_ = in_msg.network_id;

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for JOIN3");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  auto &msg = this->outbox_[outbox_index];

  msg.source_address = 0x00;
  msg.destination_address = 0x01;
  msg.original_source_address = 0x00;
  msg.original_destination_address = 0x01;
  msg.message_type = DUCO_MSG_JOIN3;
  msg.network_id = this->network_id_;
  msg.counter = 0x0D;  // JOIN3 always uses counter 13

  // Include our join network ID
  for (size_t i = 0; i < 4; i++) {
    msg.data[i] = JOIN_NETWORK_ID[i];
  }
  msg.data[4] = 0x0C;  // Device type
  msg.data_length = 5;

  this->send_outbox_message_(outbox_index);
  this->device_state_ = DucoDeviceState::JOIN3;
  this->notify_state_change_();
  ESP_LOGI(TAG, "JOIN3 packet sent");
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
  if (in_msg.data_length < 5) {
    ESP_LOGW(TAG, "JOIN4 data too short");
    return;
  }

  this->device_address_ = in_msg.data[4];
  this->device_state_ = DucoDeviceState::JOIN4;

  ESP_LOGI(TAG, "New device address: %u", this->device_address_);

  // Send ACK
  this->send_ack_(inbox_index);

  this->device_state_ = DucoDeviceState::JOIN_SUCCESSFUL;
  this->notify_state_change_();
}

void DucoboxComponent::start_disjoin() {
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

  this->send_outbox_message_(outbox_index);
  this->device_state_ = DucoDeviceState::DISJOIN_WAITING_FOR_ACK;
  this->notify_state_change_();
  ESP_LOGI(TAG, "Disjoin packet sent");
}

void DucoboxComponent::finish_disjoin_(size_t inbox_index) {
  auto &msg = this->inbox_[inbox_index];

  if (this->matching_network_id_(msg.network_id) && msg.destination_address == this->device_address_) {
    this->send_ack_(inbox_index);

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
  ESP_LOGI(TAG, "Requesting ventilation mode: %u (permanent: %s)",
           static_cast<uint8_t>(mode), permanent ? "yes" : "no");

  size_t outbox_index = this->get_outbox_free_spot_();
  if (outbox_index >= OUTBOX_SIZE) {
    ESP_LOGW(TAG, "No free outbox slot for ventilation mode");
    return;
  }

  this->reset_outbox_message_(outbox_index);
  this->prepare_ventilation_mode_message_(outbox_index, 0, permanent, true, mode, 0,
                                          this->temperature_, false, false, 1);

  auto &msg = this->outbox_[outbox_index];
  this->prefill_packet_(msg, 0x01);  // To Ducobox
  msg.counter = this->update_message_counter_();
  msg.wait_for_ack = true;

  this->send_outbox_message_(outbox_index);
}

void DucoboxComponent::send_ventilation_mode_with_percentage(uint8_t percentage) {
  ESP_LOGI(TAG, "Requesting ventilation override: %u%%", percentage);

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
  msg.data[msg.data_length++] = permanent_bit | installer_bit | set_mode_bit | static_cast<uint8_t>(mode);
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

void DucoboxComponent::send_outbox_message_(size_t outbox_index) {
  auto &msg = this->outbox_[outbox_index];

  auto packet = this->encode_packet_(msg);
  auto result = this->cc1101_->transmit_packet(packet);

  if (result == cc1101::CC1101Error::NONE) {
    msg.has_sent = true;
    if (msg.wait_for_ack) {
      msg.ack_timer = millis();
    }
    this->messages_sent_++;
  } else {
    ESP_LOGW(TAG, "Failed to transmit packet: %d", static_cast<int>(result));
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
  uint8_t byte_index = (command_number > 1) ? 1 : 0;
  uint8_t shift = ((command_number % 2) == 0) ? 4 : 0;
  uint8_t mask = 0xF0 >> shift;

  msg.data[byte_index] = (msg.data[byte_index] & ~mask) | ((command_length << shift) & mask);
}

uint8_t DucoboxComponent::get_command_length_(uint8_t byte1, uint8_t byte2, uint8_t command_number) {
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
