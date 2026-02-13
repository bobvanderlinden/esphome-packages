#pragma once

#include "esphome/components/fan/fan.h"
#include "esphome/core/component.h"
#include "../ducobox.h"

namespace esphome {
namespace ducobox {

class DucoboxFan : public fan::Fan, public Component {
 public:
  void setup() override;
  void dump_config() override;

  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

  fan::FanTraits get_traits() override;

 protected:
  void control(const fan::FanCall &call) override;
  void on_state_change_();

  DucoboxComponent *parent_{nullptr};

  // Preset mode strings (stored as static const char*)
  static const char *const PRESET_AUTO;
  static const char *const PRESET_LOW;
  static const char *const PRESET_MIDDLE;
  static const char *const PRESET_HIGH;
  static const char *const PRESET_NOT_HOME;
  static const char *const PRESET_PERM_LOW;
  static const char *const PRESET_PERM_MIDDLE;
  static const char *const PRESET_PERM_HIGH;
};

}  // namespace ducobox
}  // namespace esphome
