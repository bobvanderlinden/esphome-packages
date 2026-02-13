#include "ducobox_fan.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.fan";

// Preset mode strings
const char *const DucoboxFan::PRESET_AUTO = "Auto";
const char *const DucoboxFan::PRESET_LOW = "Low";
const char *const DucoboxFan::PRESET_MIDDLE = "Middle";
const char *const DucoboxFan::PRESET_HIGH = "High";
const char *const DucoboxFan::PRESET_NOT_HOME = "Not Home";
const char *const DucoboxFan::PRESET_PERM_LOW = "Permanent Low";
const char *const DucoboxFan::PRESET_PERM_MIDDLE = "Permanent Middle";
const char *const DucoboxFan::PRESET_PERM_HIGH = "Permanent High";

void DucoboxFan::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox Fan...");

  if (this->parent_ != nullptr) {
    this->parent_->register_fan(this);
    this->parent_->add_on_state_callback([this]() { this->on_state_change_(); });
  }

  // Initialize state from parent
  this->on_state_change_();
}

void DucoboxFan::dump_config() {
  LOG_FAN("", "Ducobox Fan", this);
}

fan::FanTraits DucoboxFan::get_traits() {
  fan::FanTraits traits{};
  traits.set_speed(false);  // Use presets instead of speed levels
  traits.set_oscillation(false);
  traits.set_direction(false);
  traits.set_supported_preset_modes({
      PRESET_AUTO,
      PRESET_LOW,
      PRESET_MIDDLE,
      PRESET_HIGH,
      PRESET_NOT_HOME,
      PRESET_PERM_LOW,
      PRESET_PERM_MIDDLE,
      PRESET_PERM_HIGH,
  });
  return traits;
}

void DucoboxFan::control(const fan::FanCall &call) {
  if (this->parent_ == nullptr) {
    return;
  }

  // Check if this is a state change (on/off)
  if (call.get_state().has_value()) {
    bool new_state = *call.get_state();
    if (new_state) {
      // Turn on - use current mode or default to AUTO
      if (!this->has_preset_mode()) {
        this->parent_->send_ventilation_mode(VentilationMode::VENT_AUTO, false);
      }
    } else {
      // Turn off - set to AUTO mode (Ducobox doesn't have a true "off" state)
      this->parent_->send_ventilation_mode(VentilationMode::VENT_AUTO, false);
    }
  }

  // Check if preset mode is being set
  if (call.has_preset_mode()) {
    const char *preset = call.get_preset_mode();
    VentilationMode mode = VentilationMode::VENT_AUTO;
    bool permanent = false;

    if (strcmp(preset, PRESET_AUTO) == 0) {
      mode = VentilationMode::VENT_AUTO;
      permanent = false;
    } else if (strcmp(preset, PRESET_LOW) == 0) {
      mode = VentilationMode::VENT_LOW;
      permanent = false;
    } else if (strcmp(preset, PRESET_MIDDLE) == 0) {
      mode = VentilationMode::VENT_MIDDLE;
      permanent = false;
    } else if (strcmp(preset, PRESET_HIGH) == 0) {
      mode = VentilationMode::VENT_HIGH;
      permanent = false;
    } else if (strcmp(preset, PRESET_NOT_HOME) == 0) {
      mode = VentilationMode::VENT_NOT_HOME;
      permanent = false;
    } else if (strcmp(preset, PRESET_PERM_LOW) == 0) {
      mode = VentilationMode::VENT_LOW;
      permanent = true;
    } else if (strcmp(preset, PRESET_PERM_MIDDLE) == 0) {
      mode = VentilationMode::VENT_MIDDLE;
      permanent = true;
    } else if (strcmp(preset, PRESET_PERM_HIGH) == 0) {
      mode = VentilationMode::VENT_HIGH;
      permanent = true;
    }

    this->parent_->send_ventilation_mode(mode, permanent);
  }
}

void DucoboxFan::on_state_change_() {
  if (this->parent_ == nullptr) {
    return;
  }

  auto mode = this->parent_->get_current_ventilation_mode();
  bool permanent = this->parent_->get_permanent_mode();

  // Update state (always "on" since Ducobox is always running)
  bool is_on = (mode != VentilationMode::VENT_AUTO);
  if (this->state != is_on) {
    this->state = is_on;
  }

  // Map mode to preset
  const char *preset = PRESET_AUTO;
  switch (mode) {
    case VentilationMode::VENT_AUTO:
      preset = PRESET_AUTO;
      break;
    case VentilationMode::VENT_LOW:
      preset = permanent ? PRESET_PERM_LOW : PRESET_LOW;
      break;
    case VentilationMode::VENT_MIDDLE:
      preset = permanent ? PRESET_PERM_MIDDLE : PRESET_MIDDLE;
      break;
    case VentilationMode::VENT_HIGH:
      preset = permanent ? PRESET_PERM_HIGH : PRESET_HIGH;
      break;
    case VentilationMode::VENT_NOT_HOME:
      preset = PRESET_NOT_HOME;
      break;
  }

  // Use the protected setter from Fan base class
  // We need to match the preset string from traits
  auto traits = this->get_traits();
  for (const char *supported_preset : traits.supported_preset_modes()) {
    if (strcmp(supported_preset, preset) == 0) {
      this->set_preset_mode_(supported_preset);
      break;
    }
  }

  this->publish_state();
}

}  // namespace ducobox
}  // namespace esphome
