#include "ducobox_binary_sensor.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.binary_sensor";

void DucoboxRequestFailedBinarySensor::setup() {
  if (this->parent_ == nullptr) {
    return;
  }
  this->parent_->add_on_state_callback([this]() { this->publish_state(this->parent_->get_mode_request_failed()); });
  this->publish_initial_state(this->parent_->get_mode_request_failed());
}

void DucoboxRequestFailedBinarySensor::dump_config() {
  LOG_BINARY_SENSOR("", "Ducobox Request Failed Binary Sensor", this);
}

}  // namespace ducobox
}  // namespace esphome
