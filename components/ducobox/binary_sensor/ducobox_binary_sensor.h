#pragma once

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/core/component.h"
#include "../ducobox.h"

namespace esphome {
namespace ducobox {

// On after a ventilation mode request was never acknowledged, until a later one succeeds.
class DucoboxRequestFailedBinarySensor : public binary_sensor::BinarySensor, public Component {
 public:
  void setup() override;
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  DucoboxComponent *parent_{nullptr};
};

}  // namespace ducobox
}  // namespace esphome
