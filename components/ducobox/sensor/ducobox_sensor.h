#pragma once

#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"
#include "../ducobox.h"

namespace esphome {
namespace ducobox {

class DucoboxRssiSensor : public sensor::Sensor, public Component {
 public:
  void setup() override;
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void on_state_change_();
  DucoboxComponent *parent_{nullptr};
};

class DucoboxLqiSensor : public sensor::Sensor, public Component {
 public:
  void setup() override;
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void on_state_change_();
  DucoboxComponent *parent_{nullptr};
};

class DucoboxMessagesReceivedSensor : public sensor::Sensor, public Component {
 public:
  void setup() override;
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void on_state_change_();
  DucoboxComponent *parent_{nullptr};
};

class DucoboxMessagesSentSensor : public sensor::Sensor, public Component {
 public:
  void setup() override;
  void dump_config() override;
  void set_parent(DucoboxComponent *parent) { this->parent_ = parent; }

 protected:
  void on_state_change_();
  DucoboxComponent *parent_{nullptr};
};

}  // namespace ducobox
}  // namespace esphome
