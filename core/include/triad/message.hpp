#pragma once

#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>

namespace triad {

using json = nlohmann::json;

enum class Endpoint {
    Ui,
    Runtime,
    Php,
    Device
};

enum class MessageKind {
    Request,
    Response,
    Event
};

struct Message {
    std::string id;
    Endpoint from = Endpoint::Ui;
    Endpoint to = Endpoint::Runtime;
    MessageKind kind = MessageKind::Request;
    std::string method;
    json payload = json::object();
    json error = nullptr;
    uint32_t timeout_ms = 30000;
};

inline const char* to_string(Endpoint e) {
    switch (e) {
        case Endpoint::Ui:      return "ui";
        case Endpoint::Runtime: return "runtime";
        case Endpoint::Php:     return "php";
        case Endpoint::Device:  return "device";
    }
    return "runtime";
}

inline Endpoint endpoint_from_string(const std::string& s) {
    if (s == "ui")     return Endpoint::Ui;
    if (s == "php")    return Endpoint::Php;
    if (s == "device") return Endpoint::Device;
    return Endpoint::Runtime;
}

inline const char* to_string(MessageKind k) {
    switch (k) {
        case MessageKind::Request:  return "request";
        case MessageKind::Response: return "response";
        case MessageKind::Event:    return "event";
    }
    return "request";
}

inline MessageKind kind_from_string(const std::string& s) {
    if (s == "response") return MessageKind::Response;
    if (s == "event")    return MessageKind::Event;
    return MessageKind::Request;
}

inline json message_to_json(const Message& m) {
    return json{
        {"id", m.id},
        {"from", to_string(m.from)},
        {"to", to_string(m.to)},
        {"kind", to_string(m.kind)},
        {"method", m.method},
        {"payload", m.payload},
        {"error", m.error}
    };
}

inline bool message_from_json(const std::string& raw, Message& out, std::string& err) {
    try {
        json j = json::parse(raw);
        if (!j.is_object()) {
            err = "message envelope must be a JSON object";
            return false;
        }
        out.id = j.value("id", "");
        out.from = endpoint_from_string(j.value("from", "ui"));
        out.to = endpoint_from_string(j.value("to", "runtime"));
        out.kind = kind_from_string(j.value("kind", "request"));
        out.method = j.value("method", "");
        out.payload = j.contains("payload") ? j["payload"] : json::object();
        out.error = j.contains("error") ? j["error"] : json(nullptr);
        return true;
    } catch (const std::exception& ex) {
        err = ex.what();
        return false;
    }
}

} // namespace triad
