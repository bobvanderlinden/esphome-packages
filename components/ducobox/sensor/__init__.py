import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_SIGNAL_STRENGTH,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_DECIBEL_MILLIWATT,
    UNIT_EMPTY,
)

from .. import CONF_DUCOBOX_ID, DucoboxComponent, ducobox_ns

DEPENDENCIES = ["ducobox"]

CONF_RSSI = "rssi"
CONF_LQI = "lqi"
CONF_MESSAGES_RECEIVED = "messages_received"
CONF_MESSAGES_SENT = "messages_sent"

DucoboxRssiSensor = ducobox_ns.class_("DucoboxRssiSensor", sensor.Sensor, cg.PollingComponent)
DucoboxLqiSensor = ducobox_ns.class_("DucoboxLqiSensor", sensor.Sensor, cg.PollingComponent)
DucoboxMessagesReceivedSensor = ducobox_ns.class_(
    "DucoboxMessagesReceivedSensor", sensor.Sensor, cg.PollingComponent
)
DucoboxMessagesSentSensor = ducobox_ns.class_(
    "DucoboxMessagesSentSensor", sensor.Sensor, cg.PollingComponent
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_DUCOBOX_ID): cv.use_id(DucoboxComponent),
        cv.Optional(CONF_RSSI): sensor.sensor_schema(
            DucoboxRssiSensor,
            device_class=DEVICE_CLASS_SIGNAL_STRENGTH,
            unit_of_measurement=UNIT_DECIBEL_MILLIWATT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            state_class=STATE_CLASS_MEASUREMENT,
            accuracy_decimals=0,
        ).extend(cv.polling_component_schema("5s")),
        cv.Optional(CONF_LQI): sensor.sensor_schema(
            DucoboxLqiSensor,
            unit_of_measurement=UNIT_EMPTY,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            state_class=STATE_CLASS_MEASUREMENT,
            accuracy_decimals=0,
        ).extend(cv.polling_component_schema("5s")),
        cv.Optional(CONF_MESSAGES_RECEIVED): sensor.sensor_schema(
            DucoboxMessagesReceivedSensor,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            accuracy_decimals=0,
        ).extend(cv.polling_component_schema("5s")),
        cv.Optional(CONF_MESSAGES_SENT): sensor.sensor_schema(
            DucoboxMessagesSentSensor,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            accuracy_decimals=0,
        ).extend(cv.polling_component_schema("5s")),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_DUCOBOX_ID])

    if rssi_config := config.get(CONF_RSSI):
        var = cg.new_Pvariable(rssi_config[CONF_ID])
        await cg.register_component(var, rssi_config)
        await sensor.register_sensor(var, rssi_config)
        cg.add(var.set_parent(parent))

    if lqi_config := config.get(CONF_LQI):
        var = cg.new_Pvariable(lqi_config[CONF_ID])
        await cg.register_component(var, lqi_config)
        await sensor.register_sensor(var, lqi_config)
        cg.add(var.set_parent(parent))

    if messages_received_config := config.get(CONF_MESSAGES_RECEIVED):
        var = cg.new_Pvariable(messages_received_config[CONF_ID])
        await cg.register_component(var, messages_received_config)
        await sensor.register_sensor(var, messages_received_config)
        cg.add(var.set_parent(parent))

    if messages_sent_config := config.get(CONF_MESSAGES_SENT):
        var = cg.new_Pvariable(messages_sent_config[CONF_ID])
        await cg.register_component(var, messages_sent_config)
        await sensor.register_sensor(var, messages_sent_config)
        cg.add(var.set_parent(parent))
