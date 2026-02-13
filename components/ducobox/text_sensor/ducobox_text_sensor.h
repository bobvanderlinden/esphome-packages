#pragma once

#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "../ducobox.h"

namespace esphome {
namespace ducobox {

class DucoboxStatusTextSensor : public text_sensor::TextSensor, public Component {
 public:
  void setup() override;
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void on_state_change_();
  const char *get_state_string_(DucoDeviceState state);

  DucoboxComponent *parent_{nullptr};
};

}  // namespace ducobox
}  // namespace esphome
