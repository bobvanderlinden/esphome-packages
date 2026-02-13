#pragma once

#include "esphome/components/button/button.h"
#include "esphome/core/component.h"
#include "../ducobox.h"

namespace esphome {
namespace ducobox {

class DucoboxJoinButton : public button::Button, public Component {
 public:
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void press_action() override;
  DucoboxComponent *parent_{nullptr};
};

class DucoboxDisjoinButton : public button::Button, public Component {
 public:
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void press_action() override;
  DucoboxComponent *parent_{nullptr};
};

}  // namespace ducobox
}  // namespace esphome
