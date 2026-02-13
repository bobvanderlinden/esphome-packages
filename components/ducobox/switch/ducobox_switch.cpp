#include "ducobox_switch.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.switch";

void DucoboxInstallerModeSwitch::setup() {
  ESP_LOGCONFIG(TAG, "Setting up Ducobox Installer Mode Switch...");

  if (this->parent_ != nullptr) {
    this->parent_->add_on_state_callback([this]() { this->on_state_change_(); });
  }

  // Initialize state from parent
  this->on_state_change_();
}

void DucoboxInstallerModeSwitch::dump_config() {
  LOG_SWITCH("", "Ducobox Installer Mode Switch", this);
}

void DucoboxInstallerModeSwitch::write_state(bool state) {
  if (this->parent_ == nullptr) {
    return;
  }

  if (state) {
    this->parent_->enable_installer_mode();
  } else {
    this->parent_->disable_installer_mode();
  }

  // Don't publish state here - wait for callback from parent
}

void DucoboxInstallerModeSwitch::on_state_change_() {
  if (this->parent_ == nullptr) {
    return;
  }

  bool installer_mode = this->parent_->get_installer_mode_active();
  if (this->state != installer_mode) {
    this->publish_state(installer_mode);
  }
}

}  // namespace ducobox
}  // namespace esphome
