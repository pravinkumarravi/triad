#include "windows_plugins.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include <cstring>
#include <string>

namespace triad {

namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// 1. deviceInfo
class DeviceInfoPlugin final : public IPlugin {
public:
    std::string name() const override { return "deviceInfo"; }
    void invoke(const std::string& method, const json&, PluginCallback cb) override {
        if (method != "get") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "deviceInfo." + method}});
            return;
        }
        SYSTEM_INFO si{};
        GetNativeSystemInfo(&si);
        std::string arch = "unknown";
        switch (si.wProcessorArchitecture) {
            case PROCESSOR_ARCHITECTURE_AMD64: arch = "x64"; break;
            case PROCESSOR_ARCHITECTURE_ARM64: arch = "arm64"; break;
            case PROCESSOR_ARCHITECTURE_INTEL: arch = "x86"; break;
            default: break;
        }
        wchar_t host[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD host_len = MAX_COMPUTERNAME_LENGTH + 1;
        GetComputerNameW(host, &host_len);

        using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
        RTL_OSVERSIONINFOW osvi{};
        osvi.dwOSVersionInfoSize = sizeof(osvi);
        if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
            auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
            if (fn) fn(&osvi);
        }

        cb(json{
            {"platform", "windows"},
            {"arch", arch},
            {"hostname", wide_to_utf8(host)},
            {"osVersion", std::to_string(osvi.dwMajorVersion) + "." + std::to_string(osvi.dwMinorVersion) + "." + std::to_string(osvi.dwBuildNumber)},
            {"cpus", static_cast<int>(si.dwNumberOfProcessors)}
        }, nullptr);
    }
};

// 2. clipboard
class ClipboardPlugin final : public IPlugin {
public:
    std::string name() const override { return "clipboard"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method == "read") {
            if (!OpenClipboard(nullptr)) {
                cb(nullptr, json{{"code", "CLIPBOARD_ERROR"}, {"message", "Failed to open clipboard"}});
                return;
            }
            std::string text;
            if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
                if (auto* ptr = static_cast<const wchar_t*>(GlobalLock(h))) {
                    text = wide_to_utf8(ptr);
                    GlobalUnlock(h);
                }
            }
            CloseClipboard();
            cb(text, nullptr);
            return;
        }
        if (method == "write") {
            if (!args.contains("text") || !args["text"].is_string()) {
                cb(nullptr, json{{"code", "INVALID_ARGS"}, {"message", "clipboard.write requires string 'text'"}});
                return;
            }
            std::wstring w = utf8_to_wide(args["text"].get<std::string>());
            if (!OpenClipboard(nullptr)) {
                cb(nullptr, json{{"code", "CLIPBOARD_ERROR"}, {"message", "Failed to open clipboard"}});
                return;
            }
            EmptyClipboard();
            SIZE_T bytes = (w.size() + 1) * sizeof(wchar_t);
            HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (!hmem) {
                CloseClipboard();
                cb(nullptr, json{{"code", "CLIPBOARD_ERROR"}, {"message", "GlobalAlloc failed"}});
                return;
            }
            std::memcpy(GlobalLock(hmem), w.c_str(), bytes);
            GlobalUnlock(hmem);
            SetClipboardData(CF_UNICODETEXT, hmem);
            CloseClipboard();
            cb(true, nullptr);
            return;
        }
        cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "clipboard." + method}});
    }
};

// 3. dialog
class DialogPlugin final : public IPlugin {
public:
    std::string name() const override { return "dialog"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        std::wstring title = utf8_to_wide(args.value("title", "Triad"));
        std::wstring message = utf8_to_wide(args.value("message", ""));
        if (method == "alert") {
            MessageBoxW(nullptr, message.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
            cb(true, nullptr);
            return;
        }
        if (method == "confirm") {
            int res = MessageBoxW(nullptr, message.c_str(), title.c_str(), MB_YESNO | MB_ICONQUESTION);
            cb(res == IDYES, nullptr);
            return;
        }
        cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "dialog." + method}});
    }
};

// 4. filePicker
class FilePickerPlugin final : public IPlugin {
public:
    std::string name() const override { return "filePicker"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "open") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "filePicker." + method}});
            return;
        }
        wchar_t buf[MAX_PATH] = {};
        std::wstring title = utf8_to_wide(args.value("title", "Open File"));
        std::string type = args.value("type", "all");
        const wchar_t* filter = L"All Files\0*.*\0";
        if (type == "image") {
            filter = L"Images\0*.png;*.jpg;*.jpeg;*.webp;*.gif\0All Files\0*.*\0";
        }
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = title.c_str();
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn)) {
            cb(json{{"cancelled", false}, {"path", wide_to_utf8(buf)}}, nullptr);
        } else {
            cb(json{{"cancelled", true}, {"path", nullptr}}, nullptr);
        }
    }
};

// 5. openUrl (strictly allows http:// and https:// only)
class OpenUrlPlugin final : public IPlugin {
public:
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
        std::string url = args["url"].get<std::string>();
        if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
            cb(nullptr, json{{"code", "DISALLOWED_SCHEME"}, {"message", "Only http:// and https:// URLs are allowed"}});
            return;
        }
        std::wstring wurl = utf8_to_wide(url);
        HINSTANCE r = ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        bool ok = reinterpret_cast<INT_PTR>(r) > 32;
        if (!ok) {
            cb(nullptr, json{{"code", "OPEN_FAILED"}, {"message", "ShellExecuteW failed"}});
        } else {
            cb(true, nullptr);
        }
    }
};

// 6. notification (honest Win32 tray balloon notification without external deps)
class NotificationPlugin final : public IPlugin {
public:
    std::string name() const override { return "notification"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "show") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "notification." + method}});
            return;
        }
        std::wstring title = utf8_to_wide(args.value("title", "Triad"));
        std::wstring body = utf8_to_wide(args.value("body", ""));
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.uID = 1001;
        nid.uFlags = NIF_INFO | NIF_TIP;
        nid.dwInfoFlags = NIIF_INFO;
        wcsncpy_s(nid.szTip, title.c_str(), _TRUNCATE);
        wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
        wcsncpy_s(nid.szInfo, body.c_str(), _TRUNCATE);
        Shell_NotifyIconW(NIM_ADD, &nid);
        Shell_NotifyIconW(NIM_MODIFY, &nid);
        Shell_NotifyIconW(NIM_DELETE, &nid);
        cb(true, nullptr);
    }
};

} // namespace

void register_windows_v1_plugins(PluginRegistry& registry) {
    registry.register_plugin(std::make_unique<DeviceInfoPlugin>());
    registry.register_plugin(std::make_unique<ClipboardPlugin>());
    registry.register_plugin(std::make_unique<DialogPlugin>());
    registry.register_plugin(std::make_unique<FilePickerPlugin>());
    registry.register_plugin(std::make_unique<OpenUrlPlugin>());
    registry.register_plugin(std::make_unique<NotificationPlugin>());
}

} // namespace triad
