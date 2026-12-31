#include "duco_radio.h"
#include "esphome/core/log.h"
#include "esphome/core/helpers.h"

namespace esphome::ducobox {
static const char *const TAG = "ducobox.radio";
static constexpr size_t MAX_PAYLOAD_SIZE = 32;

bool DucoRadio::wait_ready_() {
  uint32_t started = micros();
  while (this->miso_pin_->digital_read()) {
    if (micros() - started >= 10000) {
      ESP_LOGE(TAG, "CC1101 MISO ready timeout");
      this->mark_failed();
      return false;
    }
    delayMicroseconds(10);
  }
  return true;
}

bool DucoRadio::select_() {
  if (this->is_failed()) return false;
  this->enable();
  if (this->wait_ready_()) return true;
  this->disable();
  return false;
}

uint8_t DucoRadio::read_register_(uint8_t address) {
  if (!this->select_()) return 0xFF;
  this->transfer_byte(address | (address >= 0x30 ? 0xC0 : 0x80));
  uint8_t value = this->transfer_byte(0);
  this->disable();
  return value;
}

uint8_t DucoRadio::stable_status_(uint8_t address) {
  uint8_t previous = this->read_register_(address);
  for (uint8_t attempt = 0; attempt < 8; attempt++) {
    uint8_t current = this->read_register_(address);
    if (current == previous) return current;
    previous = current;
  }
  return previous;
}

void DucoRadio::write_register_(uint8_t address, uint8_t value) {
  if (!this->select_()) return;
  this->transfer_byte(address);
  this->transfer_byte(value);
  this->disable();
}

void DucoRadio::strobe_(uint8_t command) {
  if (!this->select_()) return;
  this->transfer_byte(command);
  this->disable();
}

void DucoRadio::read_fifo_(uint8_t *data, size_t length) {
  if (!this->select_()) return;
  this->transfer_byte(0xFF);
  this->read_array(data, length);
  this->disable();
}

bool DucoRadio::wait_state_(uint8_t state, uint32_t timeout) {
  uint32_t started = millis();
  do {
    if ((this->stable_status_(0x35) & 0x1F) == state) return true;
    delay(1);
  } while (millis() - started < timeout);
  return false;
}

void DucoRadio::setup() {
  this->spi_setup();
  this->gdo2_pin_->setup();
  // The SPI bus owns MISO's pin mode/mux. Calling setup() on the second
  // GPIO object would switch ESP8266 hardware MISO back to ordinary GPIO.
  this->cs_->digital_write(true);
  delayMicroseconds(5);
  this->cs_->digital_write(false);
  delayMicroseconds(10);
  this->cs_->digital_write(true);
  delayMicroseconds(45);
  if (!this->select_()) return;
  this->transfer_byte(0x30);  // SRES, keep CS asserted until reset completes.
  delay(1);
  bool ready = this->wait_ready_();
  this->disable();
  if (!ready) return;
  delay(10);
  uint8_t part = this->read_register_(0x30);
  this->version_ = this->read_register_(0x31);
  if (part != 0 || this->version_ == 0 || this->version_ == 0xFF) {
    ESP_LOGE(TAG, "CC1101 not found (part=%02X version=%02X)", part, this->version_);
    this->mark_failed();
    return;
  }

  // Exact register values from Arne Mauer's DucoCC1101::initReceive().
  // GDO2 asserts for CRC-valid packets. Variable length, appended RSSI/LQI.
  static const uint8_t registers[][2] = {
      {0x00, 0x07}, {0x01, 0x2E}, {0x02, 0x2E}, {0x03, 0x47},
      {0x04, 0xD3}, {0x05, 0x91}, {0x06, 0x20}, {0x07, 0x0C},
      {0x08, 0x05}, {0x09, 0x00}, {0x0A, 0x00}, {0x0B, 0x06},
      {0x0C, 0x00}, {0x0D, 0x21}, {0x0E, 0x65}, {0x0F, 0xAD},
      {0x10, 0xCA}, {0x11, 0x83}, {0x12, 0x13}, {0x13, 0x22},
      {0x14, 0xF8}, {0x15, 0x35}, {0x16, 0x07}, {0x17, 0x2F},
      {0x18, 0x08}, {0x19, 0x16}, {0x1A, 0x6C}, {0x1B, 0x43},
      {0x1C, 0x40}, {0x1D, 0x91}, {0x20, 0xFB}, {0x21, 0x56},
      {0x22, 0x10}, {0x23, 0xE9}, {0x24, 0x2A}, {0x25, 0x00},
      {0x26, 0x1F}, {0x29, 0x59}, {0x2B, 0x3F}, {0x2C, 0x81},
      {0x2D, 0x35}, {0x2E, 0x09}};
  for (const auto &entry : registers) this->write_register_(entry[0], entry[1]);
  this->write_frequency_();
  if (!this->select_()) return;
  this->transfer_byte(0x7E);
  const uint8_t power_table[8] = {this->tx_power_, 0, 0, 0, 0, 0, 0, 0};
  this->write_array(power_table, sizeof(power_table));
  this->disable();
  this->strobe_(0x33);  // Calibrate once, as the original library does.
  delay(5);
  this->recover_rx_();
  if (!this->wait_state_(0x0D, 100)) {
    ESP_LOGE(TAG, "CC1101 failed to enter RX");
    this->mark_failed();
  }
}

void DucoRadio::recover_rx_() {
  this->strobe_(0x36);
  if (!this->wait_state_(0x01, 100)) return;
  this->strobe_(0x3A);
  this->strobe_(0x34);
}

void DucoRadio::write_frequency_() {
  this->write_register_(0x0D, this->frequency_word_ >> 16);
  this->write_register_(0x0E, this->frequency_word_ >> 8);
  this->write_register_(0x0F, this->frequency_word_);
}

bool DucoRadio::tune_receive_frequency(uint32_t value) {
  // This experiment must not trigger joins, ACKs, retransmissions or test TX.
  this->receive_only_ = true;
  if (this->is_failed() || value < 0x21655C || value > 0x2165FE) return false;
  this->strobe_(0x36);
  if (!this->wait_state_(0x01, 100)) {
    this->recover_rx_();
    return false;
  }
  this->frequency_word_ = value;
  this->write_frequency_();
  this->strobe_(0x33);
  delay(1);
  if (!this->wait_state_(0x01, 100)) {
    ESP_LOGW(TAG, "Frequency calibration failed");
    this->recover_rx_();
    return false;
  }
  this->recover_rx_();
  bool receiving = this->wait_state_(0x0D, 100);
  ESP_LOGI(TAG, "Receive-only frequency: word=%06X nominal=%.0f Hz RX=%s, TX blocked",
           static_cast<unsigned>(this->frequency_word_), this->frequency_word_ * (26000000.0 / 65536.0),
           receiving ? "ready" : "failed");
  return receiving;
}

void DucoRadio::begin_rx() {
  if (!this->is_failed()) this->strobe_(0x34);
}

void DucoRadio::loop() {
  if (this->is_failed()) return;
  // Check GDO2 before sampling RXBYTES. Also drain packets queued before
  // the first FIFO read deasserted GDO2. Two status bytes follow each packet.
  bool complete = this->gdo2_pin_->digital_read();
  uint8_t available = this->stable_status_(0x3B);
  if (available & 0x80) {
    ESP_LOGW(TAG, "RX FIFO overflow, recovering");
    this->recover_rx_();
    return;
  }
  if ((available & 0x7F) < 12) return;
  // RXBYTES can include an incomplete second packet. Only inspect its
  // length byte when enough bytes for the smallest Duco packet are present.
  uint8_t length = 0;
  this->read_fifo_(&length, 1);
  if (length < 9 || length > 32) {
    ESP_LOGW(TAG, "Invalid packet length %u (FIFO %u)", length, available);
    this->recover_rx_();
    return;
  }
  if ((available & 0x7F) < length + 3) {
    // The length byte has been consumed; wait briefly for a queued packet
    // still arriving, without treating partial reception as corruption.
    uint32_t started = millis();
    do {
      available = this->stable_status_(0x3B);
      if (available & 0x80) break;
      if ((available & 0x7F) >= length + 2) break;
      delay(1);
    } while (!complete && millis() - started < 15);
    if ((available & 0x80) || (available & 0x7F) < length + 2) {
      this->recover_rx_();
      return;
    }
  }
  std::vector<uint8_t> packet(length);
  this->read_fifo_(packet.data(), length);
  uint8_t status[2]{};
  this->read_fifo_(status, 2);
  if ((status[1] & 0x80) && this->listener_ != nullptr) {
    float rssi = static_cast<int8_t>(status[0]) / 2.0f - 74.0f;
    float offset = static_cast<int8_t>(this->stable_status_(0x32)) * (26000000.0f / 16384.0f);
    char hex[format_hex_pretty_size(MAX_PAYLOAD_SIZE)];
    ESP_LOGD(TAG, "RX payload: %s (%u), RSSI=%.1f dBm LQI=%u frequency_offset=%.0f Hz",
             format_hex_pretty_to(hex, packet, '.'), static_cast<unsigned>(packet.size()), rssi, status[1] & 0x7F, offset);
    this->listener_->on_packet(packet, offset, rssi, status[1] & 0x7F);
  }
}

RadioError DucoRadio::transmit_packet(const std::vector<uint8_t> &packet) {
  if (this->is_failed()) return RadioError::TIMEOUT;
  if (this->receive_only_) {
    ESP_LOGW(TAG, "TX blocked: receive-only frequency experiment");
    return RadioError::PARAMS;
  }
  if (packet.size() < 9 || packet.size() > 32) return RadioError::PARAMS;
  char hex[format_hex_pretty_size(MAX_PAYLOAD_SIZE)];
  ESP_LOGD(TAG, "TX payload: %s (%u)", format_hex_pretty_to(hex, packet, '.'), static_cast<unsigned>(packet.size()));
  ESP_LOGD(TAG, "TX start: payload=%u bytes, MARCSTATE=%02X TXBYTES=%02X MCSM1=%02X",
           static_cast<unsigned>(packet.size()), this->stable_status_(0x35),
           this->stable_status_(0x3A), this->read_register_(0x17));
  this->strobe_(0x36);
  if (!this->wait_state_(0x01, 100)) {
    ESP_LOGW(TAG, "TX failed to enter IDLE: MARCSTATE=%02X", this->stable_status_(0x35));
    this->recover_rx_();
    return RadioError::TIMEOUT;
  }
  this->strobe_(0x3B);  // Flush TX FIFO.
  if (!this->select_()) return RadioError::TIMEOUT;
  this->transfer_byte(0x7F);
  this->transfer_byte(static_cast<uint8_t>(packet.size()));
  this->write_array(packet.data(), packet.size());
  this->disable();
  ESP_LOGD(TAG, "TX FIFO loaded: TXBYTES=%02X (expected %u)", this->stable_status_(0x3A),
           static_cast<unsigned>(packet.size() + 1));
  this->strobe_(0x35);
  // MCSM1 automatically returns to RX after transmission. Do not wait for
  // TX entry: short ACK packets can finish before the next state read.
  if (!this->wait_state_(0x0D, 100) || this->stable_status_(0x3A) != 0) {
    ESP_LOGW(TAG, "TX completion failed: MARCSTATE=%02X TXBYTES=%02X RXBYTES=%02X PKTCTRL0=%02X",
             this->stable_status_(0x35), this->stable_status_(0x3A),
             this->stable_status_(0x3B), this->read_register_(0x08));
    this->recover_rx_();
    return RadioError::TIMEOUT;
  }
  ESP_LOGD(TAG, "TX completed: RX state, empty TX FIFO");
  return RadioError::NONE;
}

void DucoRadio::dump_config() {
  ESP_LOGCONFIG(TAG, "Duco CC1101: version=0x%02X, nominal=%.0f Hz, GFSK, variable packets, 30/32 sync, receive_only=%s",
                this->version_, this->frequency_word_ * (26000000.0 / 65536.0), this->receive_only_ ? "yes" : "no");
  LOG_PIN("  CS: ", this->cs_);
  LOG_PIN("  GDO2: ", this->gdo2_pin_);
  if (this->is_failed()) return;
  ESP_LOGCONFIG(TAG, "  Actual state: MARCSTATE=%02X TXBYTES=%02X RXBYTES=%02X",
                this->stable_status_(0x35), this->stable_status_(0x3A), this->stable_status_(0x3B));
  ESP_LOGCONFIG(TAG, "  Actual packet registers: PKTLEN=%02X PKTCTRL1=%02X PKTCTRL0=%02X MCSM1=%02X",
                this->read_register_(0x06), this->read_register_(0x07),
                this->read_register_(0x08), this->read_register_(0x17));
  ESP_LOGCONFIG(TAG, "  Actual modem registers: FREQ=%02X%02X%02X MDMCFG=%02X%02X%02X DEVIATN=%02X PA=%02X",
                this->read_register_(0x0D), this->read_register_(0x0E), this->read_register_(0x0F),
                this->read_register_(0x10), this->read_register_(0x11), this->read_register_(0x12),
                this->read_register_(0x15), this->read_register_(0x3E));
}
}  // namespace esphome::ducobox
