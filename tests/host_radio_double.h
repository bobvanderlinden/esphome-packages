#pragma once

#include "../components/ducobox/duco_radio.h"

// In-memory protocol-test transport. Never linked with the real radio driver.
namespace esphome::ducobox::host_test {
inline bool collect_packets = false;
inline RadioError transmit_error = RadioError::NONE;
inline std::vector<std::vector<uint8_t>> packets;

inline void reset_radio() {
  collect_packets = true;
  transmit_error = RadioError::NONE;
  packets.clear();
}
}  // namespace esphome::ducobox::host_test
