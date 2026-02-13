import esphome.codegen as cg
from esphome.components import text_sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_STATUS,
    ENTITY_CATEGORY_DIAGNOSTIC,
)

from .. import CONF_DUCOBOX_ID, DucoboxComponent, ducobox_ns

DEPENDENCIES = ["ducobox"]

DucoboxStatusTextSensor = ducobox_ns.class_(
    "DucoboxStatusTextSensor", text_sensor.TextSensor, cg.Component
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUCOBOX_ID): cv.use_id(DucoboxComponent),
        cv.Optional(CONF_STATUS): text_sensor.text_sensor_schema(
            DucoboxStatusTextSensor,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_DUCOBOX_ID])

    if status_config := config.get(CONF_STATUS):
        var = cg.new_Pvariable(status_config[CONF_ID])
        await cg.register_component(var, status_config)
        await text_sensor.register_text_sensor(var, status_config)
        cg.add(var.set_parent(parent))
