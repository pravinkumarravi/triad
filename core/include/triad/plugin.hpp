#pragma once

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include "triad/message.hpp"

namespace triad {

using PluginCallback = std::function<void(const json& result, const json& error)>;
using PluginEventEmitter = std::function<void(const std::string& event, const json& payload)>;

// One C++ interface for all compiled-in device plugins (no dlopen, no FFI).
class IPlugin {
public:
    virtual ~IPlugin() = default;
    virtual std::string name() const = 0;
    virtual void set_event_emitter(PluginEventEmitter emitter) { emitter_ = std::move(emitter); }
    virtual void invoke(const std::string& method, const json& args, PluginCallback cb) = 0;

protected:
    void emit(const std::string& event, const json& payload) {
        if (emitter_) emitter_(name() + "." + event, payload);
    }

private:
    PluginEventEmitter emitter_;
};

class PluginRegistry {
public:
    void register_plugin(std::unique_ptr<IPlugin> plugin) {
        if (!plugin) return;
        std::string n = plugin->name();
        plugins_[n] = std::move(plugin);
    }

    void enable(const std::string& name) {
        enabled_.insert(name);
    }

    void set_event_emitter(PluginEventEmitter emitter) {
        emitter_ = std::move(emitter);
        for (auto& [_, p] : plugins_) {
            p->set_event_emitter(emitter_);
        }
    }

    bool is_enabled(const std::string& name) const {
        return enabled_.empty() || enabled_.count(name) > 0;
    }

    void dispatch(const std::string& full_method, const json& args, PluginCallback cb) {
        auto dot = full_method.find('.');
        if (dot == std::string::npos) {
            cb(nullptr, json{{"code", "INVALID_METHOD"}, {"message", "Expected <plugin>.<method>, got " + full_method}});
            return;
        }
        std::string plugin_name = full_method.substr(0, dot);
        std::string method_name = full_method.substr(dot + 1);

        auto it = plugins_.find(plugin_name);
        if (it == plugins_.end()) {
            cb(nullptr, json{{"code", "UNKNOWN_PLUGIN"}, {"message", "Plugin not registered: " + plugin_name}});
            return;
        }
        if (!is_enabled(plugin_name)) {
            cb(nullptr, json{{"code", "PLUGIN_DISABLED"}, {"message", "Plugin not enabled in triad.json: " + plugin_name}});
            return;
        }
        it->second->invoke(method_name, args, std::move(cb));
    }

private:
    std::map<std::string, std::unique_ptr<IPlugin>> plugins_;
    std::set<std::string> enabled_;
    PluginEventEmitter emitter_;
};

} // namespace triad
