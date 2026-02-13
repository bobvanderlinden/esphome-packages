import esphome.codegen as cg
from esphome.components import fan
import esphome.config_validation as cv
from esphome.const import CONF_ID

from .. import CONF_DUCOBOX_ID, DucoboxComponent, ducobox_ns

DEPENDENCIES = ["ducobox"]

DucoboxFan = ducobox_ns.class_("DucoboxFan", fan.Fan, cg.Component)

CONFIG_SCHEMA = fan.fan_schema(
    DucoboxFan,
    default_restore_mode="NO_RESTORE",
).extend(
    {
        cv.GenerateID(CONF_DUCOBOX_ID): cv.use_id(DucoboxComponent),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await fan.register_fan(var, config)

    parent = await cg.get_variable(config[CONF_DUCOBOX_ID])
    cg.add(var.set_parent(parent))
