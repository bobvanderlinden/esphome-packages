#include "ducobox_button.h"
#include "esphome/core/log.h"

namespace esphome {
namespace ducobox {

static const char *const TAG = "ducobox.button";

void DucoboxJoinButton::dump_config() {
  LOG_BUTTON("", "Ducobox Join Button", this);
}

void DucoboxJoinButton::press_action() {
  if (this->parent_ != nullptr) {
    ESP_LOGI(TAG, "Join button pressed");
    this->parent_->start_join();
  }
}

void DucoboxDisjoinButton::dump_config() {
  LOG_BUTTON("", "Ducobox Disjoin Button", this);
}

void DucoboxDisjoinButton::press_action() {
  if (this->parent_ != nullptr) {
    ESP_LOGI(TAG, "Disjoin button pressed");
    this->parent_->start_disjoin();
  }
}

}  // namespace ducobox
}  // namespace esphome
