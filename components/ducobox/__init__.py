import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import cc1101
from esphome.const import CONF_ID

CODEOWNERS = ["@bob.vanderlinden"]
DEPENDENCIES = ["cc1101"]
AUTO_LOAD = ["fan", "button", "switch", "number", "sensor", "text_sensor"]
MULTI_CONF = True

CONF_CC1101_ID = "cc1101_id"
CONF_DUCOBOX_ID = "ducobox_id"

ducobox_ns = cg.esphome_ns.namespace("ducobox")
DucoboxComponent = ducobox_ns.class_("DucoboxComponent", cg.Component)

VentilationMode = ducobox_ns.enum("VentilationMode", is_class=True)
VENTILATION_MODES = {
    "AUTO": VentilationMode.VENT_AUTO,
    "LOW": VentilationMode.VENT_LOW,
    "MIDDLE": VentilationMode.VENT_MIDDLE,
    "HIGH": VentilationMode.VENT_HIGH,
    "NOT_HOME": VentilationMode.VENT_NOT_HOME,
}

DucoDeviceState = ducobox_ns.enum("DucoDeviceState", is_class=True)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(DucoboxComponent),
        cv.Required(CONF_CC1101_ID): cv.use_id(cc1101.CC1101Component),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    cc1101_var = await cg.get_variable(config[CONF_CC1101_ID])
    cg.add(var.set_cc1101(cc1101_var))
