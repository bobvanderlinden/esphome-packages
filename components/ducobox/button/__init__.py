import esphome.codegen as cg
from esphome.components import button
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    ENTITY_CATEGORY_CONFIG,
)

from .. import CONF_DUCOBOX_ID, DucoboxComponent, ducobox_ns

DEPENDENCIES = ["ducobox"]

CONF_JOIN = "join"
CONF_DISJOIN = "disjoin"

DucoboxJoinButton = ducobox_ns.class_("DucoboxJoinButton", button.Button, cg.Component)
DucoboxDisjoinButton = ducobox_ns.class_("DucoboxDisjoinButton", button.Button, cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUCOBOX_ID): cv.use_id(DucoboxComponent),
        cv.Optional(CONF_JOIN): button.button_schema(
            DucoboxJoinButton,
            entity_category=ENTITY_CATEGORY_CONFIG,
        ).extend(cv.COMPONENT_SCHEMA),
        cv.Optional(CONF_DISJOIN): button.button_schema(
            DucoboxDisjoinButton,
            entity_category=ENTITY_CATEGORY_CONFIG,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_DUCOBOX_ID])

    if join_config := config.get(CONF_JOIN):
        var = cg.new_Pvariable(join_config[CONF_ID])
        await cg.register_component(var, join_config)
        await button.register_button(var, join_config)
        cg.add(var.set_parent(parent))

    if disjoin_config := config.get(CONF_DISJOIN):
        var = cg.new_Pvariable(disjoin_config[CONF_ID])
        await cg.register_component(var, disjoin_config)
        await button.register_button(var, disjoin_config)
        cg.add(var.set_parent(parent))
