import esphome.codegen as cg
from esphome.components import binary_sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_PROBLEM,
    ENTITY_CATEGORY_DIAGNOSTIC,
)

from .. import CONF_DUCOBOX_ID, DucoboxComponent, ducobox_ns

DEPENDENCIES = ["ducobox"]

CONF_REQUEST_FAILED = "request_failed"

DucoboxRequestFailedBinarySensor = ducobox_ns.class_(
    "DucoboxRequestFailedBinarySensor", binary_sensor.BinarySensor, cg.Component
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUCOBOX_ID): cv.use_id(DucoboxComponent),
        cv.Optional(CONF_REQUEST_FAILED): binary_sensor.binary_sensor_schema(
            DucoboxRequestFailedBinarySensor,
            device_class=DEVICE_CLASS_PROBLEM,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_DUCOBOX_ID])

    if request_failed_config := config.get(CONF_REQUEST_FAILED):
        var = cg.new_Pvariable(request_failed_config[CONF_ID])
        await cg.register_component(var, request_failed_config)
        await binary_sensor.register_binary_sensor(var, request_failed_config)
        cg.add(var.set_parent(parent))
