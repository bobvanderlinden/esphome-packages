#include "ducobox_sensor.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.sensor";

// RSSI Sensor
void DucoboxRssiSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox RSSI Sensor...");

  this->update();
}

void DucoboxRssiSensor::dump_config() {
  LOG_SENSOR("", "Ducobox RSSI Sensor", this);
}

void DucoboxRssiSensor::update() {
  // Signal statistics are not valid until a packet has been received.
  if (this->parent_ == nullptr || this->parent_->get_messages_received() == 0) {
    return;
  }

  float rssi = this->parent_->get_last_rssi();
  if (!this->has_state() || this->get_raw_state() != rssi) {
    this->publish_state(rssi);
  }
}

// LQI Sensor
void DucoboxLqiSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox LQI Sensor...");

  this->update();
}

void DucoboxLqiSensor::dump_config() {
  LOG_SENSOR("", "Ducobox LQI Sensor", this);
}

void DucoboxLqiSensor::update() {
  // Signal statistics are not valid until a packet has been received.
  if (this->parent_ == nullptr || this->parent_->get_messages_received() == 0) {
    return;
  }

  uint8_t lqi = this->parent_->get_last_lqi();
  if (!this->has_state() || this->get_raw_state() != static_cast<float>(lqi)) {
    this->publish_state(static_cast<float>(lqi));
  }
}

// Messages Received Sensor
void DucoboxMessagesReceivedSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox Messages Received Sensor...");

  this->update();
}

void DucoboxMessagesReceivedSensor::dump_config() {
  LOG_SENSOR("", "Ducobox Messages Received Sensor", this);
}

void DucoboxMessagesReceivedSensor::update() {
  if (this->parent_ == nullptr) {
    return;
  }

  uint32_t count = this->parent_->get_messages_received();
  if (!this->has_state() || this->get_raw_state() != static_cast<float>(count)) {
    this->publish_state(static_cast<float>(count));
  }
}

// Messages Sent Sensor
void DucoboxMessagesSentSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox Messages Sent Sensor...");

  this->update();
}

void DucoboxMessagesSentSensor::dump_config() {
  LOG_SENSOR("", "Ducobox Messages Sent Sensor", this);
}

void DucoboxMessagesSentSensor::update() {
  if (this->parent_ == nullptr) {
    return;
  }

  uint32_t count = this->parent_->get_messages_sent();
  if (!this->has_state() || this->get_raw_state() != static_cast<float>(count)) {
    this->publish_state(static_cast<float>(count));
  }
}

}  // namespace ducobox
}  // namespace esphome
