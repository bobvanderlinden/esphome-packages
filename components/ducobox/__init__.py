import esphome.codegen as cg
import esphome.config_validation as cv
from esphome import pins
from esphome.components import spi
from esphome.const import CONF_ID

CODEOWNERS = ["@bobvanderlinden"]
DEPENDENCIES = ["spi"]
AUTO_LOAD = ["fan", "button", "switch", "number", "sensor", "text_sensor"]
MULTI_CONF = True

CONF_CC1101_ID = "cc1101_id"
CONF_DUCOBOX_ID = "ducobox_id"
CONF_RADIO = "radio"
CONF_GDO2_PIN = "gdo2_pin"
CONF_MISO_PIN = "miso_pin"
CONF_FREQUENCY_WORD = "frequency_word"
CONF_RECEIVE_ONLY = "receive_only"
CONF_TX_POWER = "tx_power"
CONF_ENROLLMENT_PROFILE = "enrollment_profile"

ducobox_ns = cg.esphome_ns.namespace("ducobox")
DucoboxComponent = ducobox_ns.class_("DucoboxComponent", cg.Component)
DucoRadio = ducobox_ns.class_("DucoRadio", cg.Component, spi.SPIDevice)

VentilationMode = ducobox_ns.enum("VentilationMode", is_class=True)
VENTILATION_MODES = {
    "AUTO": VentilationMode.VENT_AUTO,
    "LOW": VentilationMode.VENT_LOW,
    "MIDDLE": VentilationMode.VENT_MIDDLE,
    "HIGH": VentilationMode.VENT_HIGH,
    "NOT_HOME": VentilationMode.VENT_NOT_HOME,
}
DucoDeviceState = ducobox_ns.enum("DucoDeviceState", is_class=True)
EnrollmentProfile = ducobox_ns.enum("EnrollmentProfile", is_class=True)
ENROLLMENT_PROFILES = {
    "legacy_co2": EnrollmentProfile.LEGACY_CO2,
    "rf_battery": EnrollmentProfile.RF_BATTERY,
}

# CC1101 PATABLE values at 868 MHz.
TX_POWERS = {
    -20: 0x0F,
    -15: 0x1E,
    -10: 0x26,
    0: 0x50,
    5: 0x81,
    10: 0xC1,
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(DucoboxComponent),
        cv.Optional(CONF_ENROLLMENT_PROFILE, default="legacy_co2"): cv.enum(ENROLLMENT_PROFILES),
        cv.Required(CONF_RADIO): cv.Schema({
            cv.GenerateID(): cv.declare_id(DucoRadio),
            cv.Required(CONF_GDO2_PIN): pins.internal_gpio_input_pin_schema,
            cv.Required(CONF_MISO_PIN): pins.internal_gpio_input_pin_schema,
            cv.Optional(CONF_FREQUENCY_WORD, default=0x2165AD): cv.All(
                cv.hex_uint32_t, cv.int_range(min=0x21655C, max=0x2165FE)
            ),
            cv.Optional(CONF_RECEIVE_ONLY, default=False): cv.boolean,
            cv.Optional(CONF_TX_POWER, default="10dBm"): cv.All(
                cv.decibel, cv.enum(TX_POWERS, int=True)
            ),
        }).extend(cv.COMPONENT_SCHEMA).extend(spi.spi_device_schema(cs_pin_required=True)),
    }
).extend(cv.COMPONENT_SCHEMA)

async def to_code(config):
    radio_config = config[CONF_RADIO]
    radio = cg.new_Pvariable(radio_config[CONF_ID])
    await cg.register_component(radio, radio_config)
    await spi.register_spi_device(radio, radio_config)
    pin = await cg.gpio_pin_expression(radio_config[CONF_GDO2_PIN])
    cg.add(radio.set_gdo2_pin(pin))
    miso_pin = await cg.gpio_pin_expression(radio_config[CONF_MISO_PIN])
    cg.add(radio.set_miso_pin(miso_pin))
    cg.add(radio.set_frequency_word(radio_config[CONF_FREQUENCY_WORD]))
    cg.add(radio.set_receive_only(radio_config[CONF_RECEIVE_ONLY]))
    cg.add(radio.set_tx_power(radio_config[CONF_TX_POWER]))

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_cc1101(radio))
    cg.add(var.set_enrollment_profile(config[CONF_ENROLLMENT_PROFILE]))
