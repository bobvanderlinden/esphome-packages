import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    ENTITY_CATEGORY_CONFIG,
)

from .. import CONF_DUCOBOX_ID, DucoboxComponent, ducobox_ns

DEPENDENCIES = ["ducobox"]

CONF_INSTALLER_MODE = "installer_mode"

DucoboxInstallerModeSwitch = ducobox_ns.class_(
    "DucoboxInstallerModeSwitch", switch.Switch, cg.Component
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUCOBOX_ID): cv.use_id(DucoboxComponent),
        cv.Optional(CONF_INSTALLER_MODE): switch.switch_schema(
            DucoboxInstallerModeSwitch,
            entity_category=ENTITY_CATEGORY_CONFIG,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_DUCOBOX_ID])

    if installer_mode_config := config.get(CONF_INSTALLER_MODE):
        var = cg.new_Pvariable(installer_mode_config[CONF_ID])
        await cg.register_component(var, installer_mode_config)
        await switch.register_switch(var, installer_mode_config)
        cg.add(var.set_parent(parent))
