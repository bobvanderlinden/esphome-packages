#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"
#include "../ducobox.h"

namespace esphome {
namespace ducobox {

class DucoboxInstallerModeSwitch : public switch_::Switch, public Component {
 public:
  void setup() override;
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void write_state(bool state) override;
  void on_state_change_();

  DucoboxComponent *parent_{nullptr};
};

}  // namespace ducobox
}  // namespace esphome
