# Triad Device Plugin Guide

Plugins live under `plugins/<name>/`:

```
plugins/<name>/
  plugin.json    # methods, events, argument types, permissions per platform
  windows/
  android/
  ios/
```

## C++ Interface
Every plugin implements `triad::IPlugin` from [core/include/triad/plugin.hpp](../core/include/triad/plugin.hpp):

- `std::string name() const`
- `void invoke(const std::string& method, const json& args, PluginCallback cb)`
- Optional events via `emit(event, payload)`

Plugins are **compiled in at build time**. Triad does not load native libraries at runtime or expose FFI.

## Calling from UI & `bridge.js`
- Declarative HTML: `<button data-call="device.<plugin>.<method>" data-args='{}' data-into="#out">Call</button>`
- JavaScript (`app/bridge.js`): `await device.<plugin>.<method>(args)`
- Binary data travels as a file path or in-app URL, never base64 in JSON.

## Built-in v1 Plugins
`deviceInfo`, `clipboard`, `dialog`, `filePicker`, `openUrl`, `notification`.
