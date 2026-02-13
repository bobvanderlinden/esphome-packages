#pragma once

#include "esphome/components/number/number.h"
#include "esphome/core/component.h"
#include "../ducobox.h"

namespace esphome {
namespace ducobox {

class DucoboxTemperatureNumber : public number::Number, public Component {
 public:
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void control(float value) override;
  DucoboxComponent *parent_{nullptr};
};

class DucoboxOverridePercentageNumber : public number::Number, public Component {
 public:
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void control(float value) override;
  DucoboxComponent *parent_{nullptr};
};

}  // namespace ducobox
}  // namespace esphome
