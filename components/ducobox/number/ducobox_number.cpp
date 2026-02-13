#include "ducobox_number.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.number";

void DucoboxTemperatureNumber::dump_config() {
  LOG_NUMBER("", "Ducobox Temperature Number", this);
}

void DucoboxTemperatureNumber::control(float value) {
  if (this->parent_ == nullptr) {
    return;
  }

  // Convert from degrees Celsius to tenths of degrees (21.0 -> 210)
  int temperature = static_cast<int>(value * 10);
  this->parent_->set_temperature(temperature);
  this->publish_state(value);
  ESP_LOGD(TAG, "Set temperature to %.1f°C", value);
}

void DucoboxOverridePercentageNumber::dump_config() {
  LOG_NUMBER("", "Ducobox Override Percentage Number", this);
}

void DucoboxOverridePercentageNumber::control(float value) {
  if (this->parent_ == nullptr) {
    return;
  }

  uint8_t percentage = static_cast<uint8_t>(value);
  this->parent_->send_ventilation_mode_with_percentage(percentage);
  this->publish_state(value);
  ESP_LOGD(TAG, "Set override percentage to %u%%", percentage);
}

}  // namespace ducobox
}  // namespace esphome
