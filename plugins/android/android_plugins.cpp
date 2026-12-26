#include "android_plugins.hpp"

#include <atomic>
#include <memory>
#include <string>

namespace triad {

namespace {

std::atomic<uint64_t> g_next_plugin_req{1};

std::string next_req_id() {
    return "aplg_" + std::to_string(g_next_plugin_req.fetch_add(1));
}

class DeviceInfoPlugin final : public IPlugin {
public:
    explicit DeviceInfoPlugin(AndroidPluginInvoker inv) : inv_(std::move(inv)) {}
    std::string name() const override { return "deviceInfo"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "get") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "deviceInfo." + method}});
            return;
        }
        inv_(next_req_id(), name(), method, args, std::move(cb));
    }
private:
    AndroidPluginInvoker inv_;
};

class ClipboardPlugin final : public IPlugin {
public:
    explicit ClipboardPlugin(AndroidPluginInvoker inv) : inv_(std::move(inv)) {}
    std::string name() const override { return "clipboard"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method == "write") {
            if (!args.contains("text") || !args["text"].is_string()) {
                cb(nullptr, json{{"code", "INVALID_ARGS"}, {"message", "clipboard.write requires string 'text'"}});
                return;
            }
            inv_(next_req_id(), name(), method, args, std::move(cb));
            return;
        }
        if (method == "read") {
            inv_(next_req_id(), name(), method, args, std::move(cb));
            return;
        }
        cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "clipboard." + method}});
    }
private:
    AndroidPluginInvoker inv_;
};

class DialogPlugin final : public IPlugin {
public:
    explicit DialogPlugin(AndroidPluginInvoker inv) : inv_(std::move(inv)) {}
    std::string name() const override { return "dialog"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "alert" && method != "confirm") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "dialog." + method}});
            return;
        }
        inv_(next_req_id(), name(), method, args, std::move(cb));
    }
private:
    AndroidPluginInvoker inv_;
};

class FilePickerPlugin final : public IPlugin {
public:
    explicit FilePickerPlugin(AndroidPluginInvoker inv) : inv_(std::move(inv)) {}
    std::string name() const override { return "filePicker"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "open") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "filePicker." + method}});
            return;
        }
        inv_(next_req_id(), name(), method, args, std::move(cb));
    }
private:
    AndroidPluginInvoker inv_;
};

class OpenUrlPlugin final : public IPlugin {
public:
    explicit OpenUrlPlugin(AndroidPluginInvoker inv) : inv_(std::move(inv)) {}
    std::string name() const override { return "openUrl"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "open") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "openUrl." + method}});
            return;
        }
        if (!args.contains("url") || !args["url"].is_string()) {
            cb(nullptr, json{{"code", "INVALID_ARGS"}, {"message", "openUrl.open requires string 'url'"}});
            return;
        }
        const std::string url = args["url"].get<std::string>();
        if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
            cb(nullptr, json{{"code", "DISALLOWED_SCHEME"}, {"message", "Only http:// and https:// URLs are allowed"}});
            return;
        }
        inv_(next_req_id(), name(), method, args, std::move(cb));
    }
private:
    AndroidPluginInvoker inv_;
};

class NotificationPlugin final : public IPlugin {
public:
    explicit NotificationPlugin(AndroidPluginInvoker inv) : inv_(std::move(inv)) {}
    std::string name() const override { return "notification"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "show") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "notification." + method}});
            return;
        }
        inv_(next_req_id(), name(), method, args, std::move(cb));
    }
private:
    AndroidPluginInvoker inv_;
};

} // namespace

void register_android_v1_plugins(PluginRegistry& registry, AndroidPluginInvoker invoker) {
    registry.register_plugin(std::make_unique<DeviceInfoPlugin>(invoker));
    registry.register_plugin(std::make_unique<ClipboardPlugin>(invoker));
    registry.register_plugin(std::make_unique<DialogPlugin>(invoker));
    registry.register_plugin(std::make_unique<FilePickerPlugin>(invoker));
    registry.register_plugin(std::make_unique<OpenUrlPlugin>(invoker));
    registry.register_plugin(std::make_unique<NotificationPlugin>(std::move(invoker)));
}

} // namespace triad
