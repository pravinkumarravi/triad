#pragma once

#include <functional>
#include <string>
#include "triad/plugin.hpp"

namespace triad {

using AndroidPluginInvoker = std::function<void(
    const std::string& req_id,
    const std::string& plugin,
    const std::string& method,
    const json& args,
    PluginCallback cb
)>;

// Registers all 6 compiled-in Android v1 device plugins into registry:
// deviceInfo, clipboard, dialog, filePicker, openUrl, notification.
void register_android_v1_plugins(PluginRegistry& registry, AndroidPluginInvoker invoker);

} // namespace triad
