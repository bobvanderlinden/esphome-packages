#include "components/ducobox/sensor/ducobox_sensor.h"
#include <cassert>
#include <type_traits>

using namespace esphome::ducobox;

template<typename SensorType> void check_missing_parent() {
  static_assert(std::is_base_of<esphome::PollingComponent, SensorType>::value);
  SensorType sensor;
  sensor.setup();
  sensor.update();
  assert(!sensor.has_state());
}

int main() {
  check_missing_parent<DucoboxRssiSensor>();
  check_missing_parent<DucoboxLqiSensor>();
  check_missing_parent<DucoboxMessagesReceivedSensor>();
  check_missing_parent<DucoboxMessagesSentSensor>();

  DucoboxComponent parent;
  DucoboxRssiSensor rssi;
  DucoboxLqiSensor lqi;
  DucoboxMessagesReceivedSensor received;
  DucoboxMessagesSentSensor sent;
  rssi.set_parent(&parent);
  lqi.set_parent(&parent);
  received.set_parent(&parent);
  sent.set_parent(&parent);
  rssi.setup();
  lqi.setup();
  received.setup();
  sent.setup();
  assert(!rssi.has_state() && !lqi.has_state());
  assert(received.publications == 1 && received.raw_state == 0);
  assert(sent.publications == 1 && sent.raw_state == 0);

  // A state notification before transmit cannot keep the next poll stale.
  sent.update();
  parent.sent = 1;
  sent.update();
  assert(sent.raw_state == 1 && sent.publications == 2);
  rssi.update();
  lqi.update();
  assert(!rssi.has_state() && !lqi.has_state());

  parent.received = 1;
  parent.rssi = -73.5f;
  parent.lqi = 92;
  rssi.update();
  lqi.update();
  received.update();
  assert(rssi.raw_state == -73.5f && rssi.publications == 1);
  assert(lqi.raw_state == 92 && lqi.publications == 1);
  assert(received.raw_state == 1 && received.publications == 2);

  for (unsigned iteration = 0; iteration < 3; ++iteration) {
    rssi.update();
    lqi.update();
    received.update();
    sent.update();
  }
  assert(rssi.publications == 1 && lqi.publications == 1);
  assert(received.publications == 2 && sent.publications == 2);

  // Zero is a valid signal reading after reception, not an unknown marker.
  parent.received = 2;
  parent.rssi = 0;
  parent.lqi = 0;
  rssi.update();
  lqi.update();
  received.update();
  assert(rssi.raw_state == 0 && rssi.publications == 2);
  assert(lqi.raw_state == 0 && lqi.publications == 2);
  assert(received.raw_state == 2 && received.publications == 3);

  // Setup also publishes existing statistics if the parent is already active.
  DucoboxRssiSensor late_rssi;
  DucoboxMessagesSentSensor late_sent;
  late_rssi.set_parent(&parent);
  late_sent.set_parent(&parent);
  late_rssi.setup();
  late_sent.setup();
  assert(late_rssi.has_state() && late_rssi.raw_state == 0);
  assert(late_sent.has_state() && late_sent.raw_state == 1);
}
