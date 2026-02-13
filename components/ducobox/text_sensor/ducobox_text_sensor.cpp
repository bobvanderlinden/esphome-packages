#include "ducobox_text_sensor.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.text_sensor";

void DucoboxStatusTextSensor::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox Status Text Sensor...");

  if (this->parent_ != nullptr) {
    this->parent_->add_on_state_callback([this]() { this->on_state_change_(); });
  }

  // Initialize state
  this->on_state_change_();
}

void DucoboxStatusTextSensor::dump_config() {
  LOG_TEXT_SENSOR("", "Ducobox Status Text Sensor", this);
}

void DucoboxStatusTextSensor::on_state_change_() {
  if (this->parent_ == nullptr) {
    return;
  }

  DucoDeviceState state = this->parent_->get_device_state();
  const char *state_str = this->get_state_string_(state);
  this->publish_state(state_str);
}

const char *DucoboxStatusTextSensor::get_state_string_(DucoDeviceState state) {
  switch (state) {
    case DucoDeviceState::NOT_INITIALIZED:
      return "Not Initialized";
    case DucoDeviceState::JOIN1:
      return "Joining (Step 1)";
    case DucoDeviceState::JOIN2:
      return "Joining (Step 2)";
    case DucoDeviceState::JOIN3:
      return "Joining (Step 3)";
    case DucoDeviceState::JOIN4:
      return "Joining (Step 4)";
    case DucoDeviceState::JOIN_SUCCESSFUL:
      return "Join Successful";
    case DucoDeviceState::DISJOIN_REQUEST:
      return "Disjoining";
    case DucoDeviceState::DISJOIN_WAITING_FOR_ACK:
      return "Disjoin Waiting ACK";
    case DucoDeviceState::DISJOIN_WAITING_FOR_CONFIRMATION:
      return "Disjoin Confirming";
    case DucoDeviceState::DISJOINTED:
      return "Disjointed";
    case DucoDeviceState::INITIALIZED:
      return "Connected";
    default:
      return "Unknown";
  }
}

}  // namespace ducobox
}  // namespace esphome
