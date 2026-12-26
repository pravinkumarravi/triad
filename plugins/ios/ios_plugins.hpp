#pragma once

#include "triad/plugin.hpp"

namespace triad {

// Registers all 6 compiled-in iOS v1 device plugins into registry:
// deviceInfo, clipboard, dialog, filePicker, openUrl, notification.
void register_ios_v1_plugins(PluginRegistry& registry);

} // namespace triad
