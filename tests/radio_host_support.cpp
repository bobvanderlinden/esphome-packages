// Only application loop bookkeeping is stubbed. Component::mark_failed and
// its error flags still use ESPHome's real implementation.
#include "esphome/core/application.h"

namespace esphome {
Application App;
void Application::disable_component_loop_(Component *) {}
// No logger or output transport is configured. Arguments still execute.
void esp_log_printf_(int, const char *, int, const char *, ...) {}
}  // namespace esphome
