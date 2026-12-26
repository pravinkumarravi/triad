#pragma once

#include "triad/plugin.hpp"

namespace triad {

// Registers all v1 compiled-in Windows device plugins into registry:
// deviceInfo, clipboard, dialog, filePicker, openUrl, notification.
void register_windows_v1_plugins(PluginRegistry& registry);

} // namespace triad
