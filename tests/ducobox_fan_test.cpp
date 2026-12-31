// Host only: real fan calls and protocol encoding, in-memory radio transport.
#include "../components/ducobox/fan/ducobox_fan.h"
#include "host_radio_double.h"
#include <cassert>
#include <cstring>

using namespace esphome::ducobox;

class FanTestComponent : public DucoboxComponent {
 public:
  FanTestComponent() {
    this->device_state_ = DucoDeviceState::INITIALIZED;
    this->device_address_ = 2;
    this->network_id_ = {0x12, 0x34, 0x56, 0x78};
    this->release_outbox();
  }

  void release_outbox() {
    for (auto &message : this->outbox_) {
      message.has_sent = true;
      message.wait_for_ack = false;
    }
  }

  // Exercise the production confirmation decoder and registered state callback.
  // Incoming bit 0x08 means permanent, unlike outgoing request bit 0x08.
  void confirm(uint8_t wire_mode, bool permanent) {
    auto &message = this->inbox_[0];
    message.data_length = 4;
    message.data[0] = 0x20;
    message.data[1] = 0;
    message.data[2] = 0x12;
    message.data[3] = wire_mode | (permanent ? 0x08 : 0);
    this->process_new_ventilation_mode_(0, 0, 2);
  }
};

struct ModeCase {
  VentilationMode mode;
  uint8_t wire_mode;
  bool permanent;
  const char *preset;
};

static const ModeCase MODES[] = {
    {VentilationMode::VENT_AUTO, 0x00, false, "Auto"},
    {VentilationMode::VENT_LOW, 0x04, false, "Low"},
    {VentilationMode::VENT_MIDDLE, 0x05, false, "Middle"},
    {VentilationMode::VENT_HIGH, 0x06, false, "High"},
    {VentilationMode::VENT_NOT_HOME, 0x07, false, "Not Home"},
    {VentilationMode::VENT_LOW, 0x04, true, "Permanent Low"},
    {VentilationMode::VENT_MIDDLE, 0x05, true, "Permanent Middle"},
    {VentilationMode::VENT_HIGH, 0x06, true, "Permanent High"},
};

struct FanFixture {
  DucoRadio radio;  // Real radio driver is never linked or set up.
  FanTestComponent parent;
  DucoboxFan fan;
  bool battery;
  unsigned publications{0};

  explicit FanFixture(bool battery) : battery(battery) {
    parent.set_cc1101(&radio);
    if (battery) {
      parent.set_enrollment_profile(EnrollmentProfile::RF_BATTERY);
    }  // Legacy deliberately uses the production default.
    fan.set_restore_mode(esphome::fan::FanRestoreMode::NO_RESTORE);
    fan.set_parent(&parent);
    fan.add_on_state_callback([this]() { ++this->publications; });
    fan.setup();  // Only fan setup, never protocol/radio setup or preferences.
    assert(publications == 1);
    check_state(MODES[0]);
  }

  uint8_t wire_mode(const ModeCase &mode) const {
    return battery && mode.mode == VentilationMode::VENT_AUTO ? 0x01 : mode.wire_mode;
  }

  void check_state(const ModeCase &mode) {
    assert(parent.get_current_ventilation_mode() == mode.mode);
    assert(parent.get_permanent_mode() == mode.permanent);
    assert(fan.state == (mode.mode != VentilationMode::VENT_NOT_HOME));
    assert(fan.get_preset_mode() == mode.preset);
  }

  void confirm(const ModeCase &mode) {
    const bool changed = parent.get_current_ventilation_mode() != mode.mode ||
                         parent.get_permanent_mode() != mode.permanent;
    const unsigned previous = publications;
    parent.confirm(wire_mode(mode), mode.permanent);
    assert(publications == previous + (changed ? 1 : 0));
    check_state(mode);
  }

  void begin_request() {
    parent.release_outbox();
    host_test::reset_radio();
  }

  void check_request(const ModeCase &mode) {
    // Exact single-request count also catches state+preset double sends.
    assert(host_test::packets.size() == 1);
    const auto &packet = host_test::packets.front();
    assert(packet.size() == 17);
    assert(packet[0] == DUCO_MSG_MESSAGE);
    assert(packet[1] == 0x12 && packet[2] == 0x34 && packet[3] == 0x56 && packet[4] == 0x78);
    assert(packet[8] == (battery ? 0xFF : 0x00));
    const uint8_t button = mode.mode == VentilationMode::VENT_HIGH ? 3 :
                           mode.mode == VentilationMode::VENT_MIDDLE ? 2 :
                           mode.mode == VentilationMode::VENT_AUTO ? 0 : 1;
    const std::vector<uint8_t> expected = {
        0x60, 0x00, 0x22, 0x00,
        static_cast<uint8_t>(wire_mode(mode) | 0x08 | (mode.permanent ? 0x20 : 0)),
        0x6E, 0x00, static_cast<uint8_t>(0x08 | button | (mode.permanent ? 0x04 : 0))};
    assert(std::vector<uint8_t>(packet.begin() + 9, packet.end()) == expected);
  }

  void test_state_only() {
    // On must select Auto even when already on in a manual/permanent mode.
    // Both On and Off must clear the outgoing permanent bit for every mode.
    for (const auto &initial : MODES) {
      for (const bool requested_state : {false, true}) {
        confirm(initial);
        begin_request();
        const unsigned previous = publications;
        auto call = fan.make_call();
        call.set_state(requested_state);
        assert(!call.has_preset_mode());
        call.perform();
        const auto &target = MODES[requested_state ? 0 : 4];
        check_request(target);  // Off=0x0F; Auto=0x09 battery, 0x08 legacy.
        assert(publications == previous);  // No optimistic local state change.
        check_state(initial);
        confirm(target);
      }
    }
  }

  void test_explicit_presets() {
    for (const auto &target : MODES) {
      // Test preset alone and both conflicting and matching binary states.
      for (const int state_option : {-1, 0, 1}) {
        confirm(MODES[6]);  // Start from confirmed Permanent Middle.
        begin_request();
        const unsigned previous = publications;
        auto call = fan.make_call();
        if (state_option != -1) {
          call.set_state(state_option != 0);
        }
        call.set_preset_mode(target.preset);
        assert(call.has_preset_mode());  // Real ESPHome traits validation.
        assert(std::strcmp(call.get_preset_mode(), target.preset) == 0);
        call.perform();
        check_request(target);  // Includes On+High and Off+Auto, exactly once.
        assert(publications == previous);
        check_state(MODES[6]);
        confirm(target);  // Explicit Not Home publishes false even with On.
      }
    }
  }

  void test_confirmations() {
    const auto packets_before = host_test::packets.size();
    for (const auto &mode : MODES) {
      confirm(MODES[4]);
      confirm(mode);  // Auto/Low/Middle/High and permanent manual publish on.
      confirm(mode);  // Duplicate confirmation does not publish again.
    }
    confirm(MODES[0]);
    confirm(MODES[4]);  // Confirmed Away publishes off.
    confirm(MODES[0]);  // Confirmed Auto publishes on again.
    assert(host_test::packets.size() == packets_before);  // Confirmations never send requests.
  }

  void run() {
    test_state_only();
    test_explicit_presets();
    test_confirmations();
    begin_request();
    fan.make_call().perform();
    assert(host_test::packets.empty());
  }
};

int main() {
  // ESPHome's preset lists and callback contexts are lifetime allocations.
  // Keep fixtures rooted without teardown, as in firmware. Leak detection stays on.
  static auto *const legacy = new FanFixture(false);
  static auto *const battery = new FanFixture(true);
  legacy->run();
  battery->run();

  static DucoboxFan orphan;
  orphan.set_restore_mode(esphome::fan::FanRestoreMode::NO_RESTORE);
  orphan.setup();
  host_test::reset_radio();
  orphan.turn_on().perform();
  orphan.turn_off().perform();
  orphan.make_call().set_state(true).set_preset_mode("High").perform();
  assert(host_test::packets.empty());
}
