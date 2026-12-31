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
  this->set_supported_preset_modes({PRESET_AUTO, PRESET_LOW, PRESET_MIDDLE, PRESET_HIGH,
                                   PRESET_NOT_HOME, PRESET_PERM_LOW, PRESET_PERM_MIDDLE, PRESET_PERM_HIGH});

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
  this->wire_preset_modes_(traits);
  return traits;
}

void DucoboxFan::control(const fan::FanCall &call) {
  if (this->parent_ == nullptr) {
    return;
  }

  // The DucoBox has no true off state. Off selects Away; On resumes Auto.
  // An explicit preset takes precedence so a call sends only one request.
  if (call.get_state().has_value() && !call.has_preset_mode()) {
    const auto mode = *call.get_state() ? VentilationMode::VENT_AUTO : VentilationMode::VENT_NOT_HOME;
    this->parent_->send_ventilation_mode(mode, false);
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

  // Away is exposed as off, although ventilation may continue in that mode.
  const bool is_on = (mode != VentilationMode::VENT_NOT_HOME);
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

  this->set_preset_mode_(preset);

  this->publish_state();
}

}  // namespace ducobox
}  // namespace esphome
