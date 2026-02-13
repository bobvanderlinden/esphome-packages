import esphome.codegen as cg
from esphome.components import number
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_TEMPERATURE,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_CONFIG,
    UNIT_CELSIUS,
    UNIT_PERCENT,
)

from .. import CONF_DUCOBOX_ID, DucoboxComponent, ducobox_ns

DEPENDENCIES = ["ducobox"]

CONF_OVERRIDE_PERCENTAGE = "override_percentage"

DucoboxTemperatureNumber = ducobox_ns.class_(
    "DucoboxTemperatureNumber", number.Number, cg.Component
)
DucoboxOverridePercentageNumber = ducobox_ns.class_(
    "DucoboxOverridePercentageNumber", number.Number, cg.Component
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUCOBOX_ID): cv.use_id(DucoboxComponent),
        cv.Optional(CONF_TEMPERATURE): number.number_schema(
            DucoboxTemperatureNumber,
            device_class=DEVICE_CLASS_TEMPERATURE,
            entity_category=ENTITY_CATEGORY_CONFIG,
            unit_of_measurement=UNIT_CELSIUS,
        ).extend(cv.COMPONENT_SCHEMA),
        cv.Optional(CONF_OVERRIDE_PERCENTAGE): number.number_schema(
            DucoboxOverridePercentageNumber,
            entity_category=ENTITY_CATEGORY_CONFIG,
            unit_of_measurement=UNIT_PERCENT,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_DUCOBOX_ID])

    if temperature_config := config.get(CONF_TEMPERATURE):
        var = cg.new_Pvariable(temperature_config[CONF_ID])
        await cg.register_component(var, temperature_config)
        await number.register_number(
            var, temperature_config, min_value=10.0, max_value=35.5, step=0.1
        )
        cg.add(var.set_parent(parent))

    if override_config := config.get(CONF_OVERRIDE_PERCENTAGE):
        var = cg.new_Pvariable(override_config[CONF_ID])
        await cg.register_component(var, override_config)
        await number.register_number(
            var, override_config, min_value=0, max_value=100, step=1
        )
        cg.add(var.set_parent(parent))
