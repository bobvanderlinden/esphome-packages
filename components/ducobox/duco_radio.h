#pragma once

#include "esphome/core/component.h"
#include "esphome/components/spi/spi.h"
#include <vector>

namespace esphome::ducobox {

enum class RadioError { NONE, TIMEOUT, PARAMS };

class RadioListener {
 public:
  virtual void on_packet(const std::vector<uint8_t> &packet, float frequency_offset, float rssi, uint8_t lqi) = 0;
};

// FIFO transport for the original ESPEasy gateway wiring (physical GDO2).
class DucoRadio : public Component,
                  public spi::SPIDevice<spi::BIT_ORDER_MSB_FIRST, spi::CLOCK_POLARITY_LOW,
                                        spi::CLOCK_PHASE_LEADING, spi::DATA_RATE_1MHZ> {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::IO; }
  void set_gdo2_pin(InternalGPIOPin *pin) { this->gdo2_pin_ = pin; }
  void set_miso_pin(InternalGPIOPin *pin) { this->miso_pin_ = pin; }
  void register_listener(RadioListener *listener) { this->listener_ = listener; }
  void set_frequency_word(uint32_t value) { this->frequency_word_ = value; }
  void set_receive_only(bool value) { this->receive_only_ = value; }
  void set_tx_power(uint8_t pa_table_value) { this->tx_power_ = pa_table_value; }
  bool tune_receive_frequency(uint32_t value);
  void begin_rx();
  RadioError transmit_packet(const std::vector<uint8_t> &packet);

 protected:
  InternalGPIOPin *gdo2_pin_{nullptr};
  InternalGPIOPin *miso_pin_{nullptr};
  bool select_();
  bool wait_ready_();
  RadioListener *listener_{nullptr};
  uint8_t version_{0};
  uint32_t frequency_word_{0x2165AD};
  bool receive_only_{false};
  uint8_t tx_power_{0xC1};  // PATABLE value, default +10.3 dBm at 868 MHz.
  void write_frequency_();
  uint8_t read_register_(uint8_t address);
  void write_register_(uint8_t address, uint8_t value);
  void strobe_(uint8_t command);
  void read_fifo_(uint8_t *data, size_t length);
  bool wait_state_(uint8_t state, uint32_t timeout);
  uint8_t stable_status_(uint8_t address);
  void recover_rx_();
};

}  // namespace esphome::ducobox
