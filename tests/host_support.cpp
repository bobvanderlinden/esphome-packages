// Only explicitly enabled in-memory transmission is allowed. Hardware methods abort.
#include "host_radio_double.h"
#include "esphome/core/preferences.h"
#include <cstdlib>

namespace esphome {
ESPPreferences *global_preferences = nullptr;
// Persistence is outside this protocol test. Do not read or write host files.
namespace host {
ESPPreferenceObject HostPreferences::make_preference(size_t, uint32_t, bool) { std::abort(); }
bool HostPreferences::sync() { std::abort(); }
bool HostPreferenceBackend::load(uint8_t *, size_t) const { std::abort(); }
bool HostPreferenceBackend::save(const uint8_t *, size_t) const { std::abort(); }
}  // namespace host
namespace ducobox {
void DucoRadio::setup() { std::abort(); }
void DucoRadio::loop() { std::abort(); }
void DucoRadio::dump_config() { std::abort(); }
void DucoRadio::begin_rx() { std::abort(); }
RadioError DucoRadio::transmit_packet(const std::vector<uint8_t> &packet) {
  if (!host_test::collect_packets) {
    std::abort();
  }
  host_test::packets.push_back(packet);
  return host_test::transmit_error;
}
}  // namespace ducobox
}  // namespace esphome
