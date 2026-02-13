#include "ducobox_sensor.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.sensor";

// RSSI Sensor
void DucoboxRssiSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox RSSI Sensor...");

  if (this->parent_ != nullptr) {
    this->parent_->add_on_state_callback([this]() { this->on_state_change_(); });
  }
}

void DucoboxRssiSensor::dump_config() {
  LOG_SENSOR("", "Ducobox RSSI Sensor", this);
}

void DucoboxRssiSensor::on_state_change_() {
  if (this->parent_ == nullptr) {
    return;
  }

  float rssi = this->parent_->get_last_rssi();
  this->publish_state(rssi);
}

// LQI Sensor
void DucoboxLqiSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox LQI Sensor...");

  if (this->parent_ != nullptr) {
    this->parent_->add_on_state_callback([this]() { this->on_state_change_(); });
  }
}

void DucoboxLqiSensor::dump_config() {
  LOG_SENSOR("", "Ducobox LQI Sensor", this);
}

void DucoboxLqiSensor::on_state_change_() {
  if (this->parent_ == nullptr) {
    return;
  }

  uint8_t lqi = this->parent_->get_last_lqi();
  this->publish_state(static_cast<float>(lqi));
}

// Messages Received Sensor
void DucoboxMessagesReceivedSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox Messages Received Sensor...");

  if (this->parent_ != nullptr) {
    this->parent_->add_on_state_callback([this]() { this->on_state_change_(); });
  }
}

void DucoboxMessagesReceivedSensor::dump_config() {
  LOG_SENSOR("", "Ducobox Messages Received Sensor", this);
}

void DucoboxMessagesReceivedSensor::on_state_change_() {
  if (this->parent_ == nullptr) {
    return;
  }

  uint32_t count = this->parent_->get_messages_received();
  this->publish_state(static_cast<float>(count));
}

// Messages Sent Sensor
void DucoboxMessagesSentSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox Messages Sent Sensor...");

  if (this->parent_ != nullptr) {
    this->parent_->add_on_state_callback([this]() { this->on_state_change_(); });
  }
}

void DucoboxMessagesSentSensor::dump_config() {
  LOG_SENSOR("", "Ducobox Messages Sent Sensor", this);
}

void DucoboxMessagesSentSensor::on_state_change_() {
  if (this->parent_ == nullptr) {
    return;
  }

  uint32_t count = this->parent_->get_messages_sent();
  this->publish_state(static_cast<float>(count));
}

}  // namespace ducobox
}  // namespace esphome
