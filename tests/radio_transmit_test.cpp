// Exercises the production duco_radio.cpp through ESPHome's real SPI API.
#include "../components/ducobox/duco_radio.h"
#include <algorithm>
#include <array>
#include <limits>
#include <cassert>
#include <cstdio>
#include <vector>

using esphome::ducobox::RadioError;

class FakeInternalPin : public esphome::InternalGPIOPin {
 public:
  bool level{false};
  unsigned reads{0};
  unsigned setups{0};
  std::vector<bool> writes;
  void setup() override { ++this->setups; }
  void pin_mode(esphome::gpio::Flags flags) override { this->flags_ = flags; }
  esphome::gpio::Flags get_flags() const override { return this->flags_; }
  bool digital_read() override { ++this->reads; return this->level; }
  void digital_write(bool value) override { this->level = value; this->writes.push_back(value); }
  void detach_interrupt() const override {}
  esphome::ISRInternalGPIOPin to_isr() const override { return {}; }
  uint8_t get_pin() const override { return 1; }
  bool is_inverted() const override { return false; }
 protected:
  void attach_interrupt(void (*)(void *), void *, esphome::gpio::InterruptType) const override {}
  esphome::gpio::Flags flags_{esphome::gpio::FLAG_INPUT};
};

class MockRadioDelegate : public esphome::spi::SPIDelegate {
 public:
  enum class Scenario { IMMEDIATE_RX, INTERMEDIATE_TX, IDLE_TIMEOUT, COMPLETION_TIMEOUT, NONEMPTY_FIFO,
                        CALIBRATION_TIMEOUT };
  explicit MockRadioDelegate(FakeInternalPin *chip_select)
      : SPIDelegate(1000000, esphome::spi::BIT_ORDER_MSB_FIRST, esphome::spi::MODE0, chip_select) {}
  Scenario scenario{Scenario::IMMEDIATE_RX};
  std::vector<std::vector<uint8_t>> transactions;
  std::vector<uint8_t> observed_states;
  bool active{false};
  unsigned idle_strobes{0};
  unsigned completion_reads{0};
  uint8_t state{0x0D};
  uint8_t fifo_bytes{0};
  std::array<uint8_t, 3> frequency_registers{0x21, 0x65, 0xAD};
  unsigned calibration_reads{0};
  bool calibrating{false};

  void begin_transaction() override {
    assert(!this->active);
    this->active = true;
    this->transactions.emplace_back();
    SPIDelegate::begin_transaction();
  }
  void end_transaction() override {
    assert(this->active);
    this->active = false;
    SPIDelegate::end_transaction();
  }
  uint8_t transfer(uint8_t value) override {
    assert(this->active);
    auto &transaction = this->transactions.back();
    transaction.push_back(value);
    if (transaction.size() == 1) {
      switch (value) {
        case 0x33:
          this->calibrating = true;
          this->calibration_reads = 0;
          this->state = 0x05;
          break;
        case 0x36:
          this->calibrating = false;
          ++this->idle_strobes;
          this->state = this->scenario == Scenario::IDLE_TIMEOUT && this->idle_strobes == 1 ? 0x0D : 0x01;
          break;
        case 0x3B: this->fifo_bytes = 0; break;
        case 0x3A: break;  // SFRX clears the separate receive FIFO.
        case 0x35:
          this->state = this->scenario == Scenario::IMMEDIATE_RX || this->scenario == Scenario::NONEMPTY_FIFO ? 0x0D : 0x13;
          if (this->scenario != Scenario::NONEMPTY_FIFO) this->fifo_bytes = 0;
          break;
        case 0x34: this->state = 0x0D; break;
        default:
          assert(value == 0x7F || (value >= 0x0D && value <= 0x0F) || (value & 0x80));
      }
      return 0;
    }
    const uint8_t command = transaction.front();
    if (command == 0x7F) {
      ++this->fifo_bytes;
      return 0;
    }
    assert(transaction.size() == 2);
    if (command >= 0x0D && command <= 0x0F) {
      this->frequency_registers[command - 0x0D] = value;
      return 0;
    }
    assert(value == 0);
    if (command >= 0x8D && command <= 0x8F) return this->frequency_registers[command - 0x8D];
    if (command == 0xF5) {
      if (this->calibrating && this->scenario != Scenario::CALIBRATION_TIMEOUT && ++this->calibration_reads > 2) {
        this->state = 0x01;
        this->calibrating = false;
      }
      if (this->scenario == Scenario::INTERMEDIATE_TX && this->state == 0x13 && ++this->completion_reads > 2)
        this->state = 0x0D;
      this->observed_states.push_back(this->state);
      return this->state;
    }
    if (command == 0xFA) return this->fifo_bytes;
    if (command == 0x97) return 0x2F;
    if (command == 0x88) return 0x05;
    if (command == 0xFB) return 0;
    assert(false && "Unexpected register read");
    return 0;
  }
  // Reads used for diagnostics are allowed, but every transfer is still recorded.
  std::vector<std::vector<uint8_t>> writes() const {
    std::vector<std::vector<uint8_t>> result;
    for (const auto &transaction : this->transactions)
      if (!transaction.empty() && !(transaction.front() & 0x80)) result.push_back(transaction);
    return result;
  }
};

class TestRadio : public esphome::ducobox::DucoRadio {
 public:
  using esphome::spi::SPIClient::delegate_;
  using DucoRadio::read_register_;
  uint32_t frequency_word() const { return this->frequency_word_; }
};

struct RadioFixture {
  FakeInternalPin chip_select;
  FakeInternalPin miso;
  FakeInternalPin packet_ready;
  MockRadioDelegate delegate{&this->chip_select};
  TestRadio radio;
  RadioFixture() {
    this->radio.delegate_ = &this->delegate;
    this->radio.set_cs_pin(&this->chip_select);
    this->radio.set_miso_pin(&this->miso);
    this->radio.set_gdo2_pin(&this->packet_ready);
  }
  void assert_released() const {
    assert(!this->delegate.active && this->chip_select.level);
    assert(this->chip_select.writes.size() == 1 + this->delegate.transactions.size() * 2);
    for (size_t position = 1; position < this->chip_select.writes.size(); ++position)
      assert(this->chip_select.writes[position] == (position % 2 == 0));
    assert(this->miso.setups == 0);
  }
};

// Literal wire bytes, independent of the protocol encoder. First 0C is FIFO length.
static const std::vector<uint8_t> JOIN1_WIRE{0x0C, 0x01, 0x00, 0x00, 0x7C, 0x3E, 0x08, 0x02, 0x01, 0x00, 0x00, 0x00, 0x0C};
static std::vector<uint8_t> join_payload() { return {JOIN1_WIRE.begin() + 1, JOIN1_WIRE.end()}; }
static std::vector<uint8_t> fifo_transaction(const std::vector<uint8_t> &payload) {
  std::vector<uint8_t> expected{0x7F, static_cast<uint8_t>(payload.size())};
  expected.insert(expected.end(), payload.begin(), payload.end());
  return expected;
}

static void test_success(MockRadioDelegate::Scenario scenario, const std::vector<uint8_t> &payload) {
  RadioFixture fixture;
  fixture.delegate.scenario = scenario;
  assert(fixture.radio.transmit_packet(payload) == RadioError::NONE);
  const std::vector<std::vector<uint8_t>> expected{{0x36}, {0x3B}, fifo_transaction(payload), {0x35}};
  assert(fixture.delegate.writes() == expected);
  assert(fixture.delegate.state == 0x0D && fixture.delegate.fifo_bytes == 0);
  assert(!fixture.radio.is_failed());
  if (scenario == MockRadioDelegate::Scenario::INTERMEDIATE_TX)
    assert(std::count(fixture.delegate.observed_states.begin(), fixture.delegate.observed_states.end(), 0x13) >= 2);
  fixture.assert_released();
}

static void test_join_golden() {
  RadioFixture fixture;
  assert(fixture.radio.transmit_packet(join_payload()) == RadioError::NONE);
  auto expected = JOIN1_WIRE;
  expected.insert(expected.begin(), 0x7F);
  assert(fixture.delegate.writes()[2] == expected);
  fixture.assert_released();
}

static void test_failure(MockRadioDelegate::Scenario scenario) {
  RadioFixture fixture;
  fixture.delegate.scenario = scenario;
  assert(fixture.radio.transmit_packet(join_payload()) == RadioError::TIMEOUT);
  std::vector<std::vector<uint8_t>> expected{{0x36}};
  if (scenario != MockRadioDelegate::Scenario::IDLE_TIMEOUT) {
    expected.push_back({0x3B});
    expected.push_back(fifo_transaction(join_payload()));
    expected.push_back({0x35});
  }
  expected.insert(expected.end(), {{0x36}, {0x3A}, {0x34}});
  assert(fixture.delegate.writes() == expected);
  assert(fixture.delegate.state == 0x0D && !fixture.radio.is_failed());
  fixture.assert_released();
  // A recovered radio must be able to send another packet.
  fixture.delegate.scenario = MockRadioDelegate::Scenario::IMMEDIATE_RX;
  assert(fixture.radio.transmit_packet(join_payload()) == RadioError::NONE);
  fixture.assert_released();
}

static void test_malformed_payloads() {
  for (size_t length : {0U, 1U, 8U, 33U, 255U, 256U}) {
    RadioFixture fixture;
    assert(fixture.radio.transmit_packet(std::vector<uint8_t>(length)) == RadioError::PARAMS);
    assert(fixture.delegate.transactions.empty() && fixture.miso.reads == 0);
    fixture.assert_released();
  }
}

static void test_readiness_timeout() {
  RadioFixture fixture;
  fixture.miso.level = true;
  const uint32_t started = esphome::micros();
  assert(fixture.radio.transmit_packet(join_payload()) == RadioError::TIMEOUT);
  assert(esphome::micros() - started >= 10000);
  assert(fixture.radio.is_failed() && fixture.miso.reads > 1);
  assert(fixture.delegate.transactions == std::vector<std::vector<uint8_t>>{{}});
  fixture.assert_released();
  // Even if MISO subsequently becomes ready, failure blocks any further SPI.
  fixture.miso.level = false;
  assert(fixture.radio.transmit_packet(join_payload()) == RadioError::TIMEOUT);
  fixture.radio.begin_rx();
  fixture.radio.loop();
  assert(fixture.delegate.transactions.size() == 1);
  fixture.assert_released();
}

// A blocked send must not even select the chip or sample MISO. Exercise every
// accepted packet size as well as malformed packets so length checks cannot mask TX.
static void assert_transmit_blocked(RadioFixture &fixture) {
  const auto transactions = fixture.delegate.transactions;
  const auto chip_select_writes = fixture.chip_select.writes;
  const unsigned miso_reads = fixture.miso.reads;
  for (size_t length = 0; length <= 33; ++length)
    assert(fixture.radio.transmit_packet(std::vector<uint8_t>(length, 0xA5)) == RadioError::PARAMS);
  assert(fixture.radio.transmit_packet(join_payload()) == RadioError::PARAMS);
  assert(fixture.delegate.transactions == transactions);
  assert(fixture.chip_select.writes == chip_select_writes);
  assert(fixture.miso.reads == miso_reads);
  fixture.assert_released();
}

static void test_receive_only_setter() {
  RadioFixture fixture;
  fixture.radio.set_receive_only(true);
  fixture.radio.set_frequency_word(0x21655C);
  assert(fixture.radio.frequency_word() == 0x21655C);
  assert(fixture.delegate.transactions.empty());
  assert_transmit_blocked(fixture);
}

static std::vector<std::vector<uint8_t>> tuning_writes(uint32_t frequency) {
  return {{0x36}, {0x0D, static_cast<uint8_t>(frequency >> 16)},
          {0x0E, static_cast<uint8_t>(frequency >> 8)}, {0x0F, static_cast<uint8_t>(frequency)},
          {0x33}, {0x36}, {0x3A}, {0x34}};
}

static void test_tune_success() {
  for (uint32_t frequency : {0x21655CU, 0x2165ADU, 0x2165FEU}) {
    RadioFixture fixture;
    fixture.radio.set_frequency_word(0x216580);
    assert(fixture.radio.tune_receive_frequency(frequency));
    assert(fixture.radio.frequency_word() == frequency);
    assert(fixture.delegate.writes() == tuning_writes(frequency));
    // Check the reads too: SIDLE confirmation precedes FREQ writes; SCAL
    // leaves IDLE temporarily, then IDLE must be confirmed before RX recovery.
    const std::vector<std::vector<uint8_t>> expected{
        {0x36}, {0xF5, 0}, {0xF5, 0},
        {0x0D, 0x21}, {0x0E, 0x65}, {0x0F, static_cast<uint8_t>(frequency)},
        {0x33}, {0xF5, 0}, {0xF5, 0}, {0xF5, 0}, {0xF5, 0},
        {0x36}, {0xF5, 0}, {0xF5, 0}, {0x3A}, {0x34}, {0xF5, 0}, {0xF5, 0}};
    assert(fixture.delegate.transactions == expected);
    const std::vector<uint8_t> expected_states{0x01, 0x01, 0x05, 0x05, 0x01, 0x01,
                                                0x01, 0x01, 0x0D, 0x0D};
    assert(fixture.delegate.observed_states == expected_states);
    assert(fixture.delegate.state == 0x0D && !fixture.radio.is_failed());
    for (uint8_t offset = 0; offset < 3; ++offset)
      assert(fixture.radio.read_register_(0x0D + offset) ==
             static_cast<uint8_t>(frequency >> (8 * (2 - offset))));
    assert_transmit_blocked(fixture);
  }
}

static void test_tune_invalid_range() {
  for (uint32_t frequency : {0U, 0x21655BU, 0x2165FFU, 0x12165ADU,
                             std::numeric_limits<uint32_t>::max()}) {
    for (bool already_blocked : {false, true}) {
      RadioFixture fixture;
      fixture.radio.set_receive_only(already_blocked);
      fixture.radio.set_frequency_word(0x216580);
      assert(!fixture.radio.tune_receive_frequency(frequency));
      assert(fixture.radio.frequency_word() == 0x216580);
      assert(fixture.delegate.transactions.empty() && fixture.miso.reads == 0);
      assert_transmit_blocked(fixture);
    }
  }
}

static void test_tune_calibration_failure() {
  RadioFixture fixture;
  fixture.delegate.scenario = MockRadioDelegate::Scenario::CALIBRATION_TIMEOUT;
  assert(!fixture.radio.tune_receive_frequency(0x21655C));
  assert(fixture.delegate.writes() == tuning_writes(0x21655C));
  assert(std::count(fixture.delegate.observed_states.begin(), fixture.delegate.observed_states.end(), 0x05) > 2);
  // Recovery must confirm IDLE before flushing RX, and must never load TX or STX.
  const auto &transactions = fixture.delegate.transactions;
  const std::vector<std::vector<uint8_t>> recovery{{0x36}, {0xF5, 0}, {0xF5, 0}, {0x3A}, {0x34}};
  assert(transactions.size() >= recovery.size());
  assert(std::equal(recovery.begin(), recovery.end(), transactions.end() - recovery.size()));
  assert(fixture.delegate.state == 0x0D && !fixture.radio.is_failed());
  assert_transmit_blocked(fixture);
  // A new calibration can succeed after recovery, but still cannot enable TX.
  fixture.delegate.scenario = MockRadioDelegate::Scenario::IMMEDIATE_RX;
  assert(fixture.radio.tune_receive_frequency(0x2165FE));
  assert(fixture.delegate.state == 0x0D && !fixture.radio.is_failed());
  assert_transmit_blocked(fixture);
}

int main() {
  test_join_golden();
  test_success(MockRadioDelegate::Scenario::IMMEDIATE_RX, join_payload());
  test_success(MockRadioDelegate::Scenario::INTERMEDIATE_TX, join_payload());
  test_success(MockRadioDelegate::Scenario::IMMEDIATE_RX, std::vector<uint8_t>(9, 0xA5));
  test_success(MockRadioDelegate::Scenario::IMMEDIATE_RX, std::vector<uint8_t>(32, 0x5A));
  test_failure(MockRadioDelegate::Scenario::IDLE_TIMEOUT);
  test_failure(MockRadioDelegate::Scenario::COMPLETION_TIMEOUT);
  test_failure(MockRadioDelegate::Scenario::NONEMPTY_FIFO);
  test_malformed_payloads();
  test_readiness_timeout();
  test_receive_only_setter();
  test_tune_success();
  test_tune_invalid_range();
  test_tune_calibration_failure();
  std::puts("PASS: 14 radio test groups");
}
