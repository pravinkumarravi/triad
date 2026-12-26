#include "triad/windows_view.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include <webview/webview.h>
#include <nlohmann/json.hpp>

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

std::string mime_type_for(const std::filesystem::path& p) {
    auto ext = p.extension().string();
    for (auto& c : ext) c = static_cast<char>(tolower(c));
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".js" || ext == ".mjs")   return "application/javascript; charset=utf-8";
    if (ext == ".css")                   return "text/css; charset=utf-8";
    if (ext == ".json")                  return "application/json; charset=utf-8";
    if (ext == ".svg")                   return "image/svg+xml";
    if (ext == ".png")                   return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".ico")                   return "image/x-icon";
    return "application/octet-stream";
}

std::string extract_origin(const std::string& url) {
    auto scheme_end = url.find("://");
    if (scheme_end == std::string::npos) return "";
    auto path_start = url.find('/', scheme_end + 3);
    if (path_start == std::string::npos) return url + "/";
    return url.substr(0, path_start + 1);
}

// Simple WebView2 event handler helper using COM AddRef/Release without external WRL dependency.
template <typename Interface, typename Callback>
class ComEventHandler : public Interface {
public:
    explicit ComEventHandler(Callback cb) : cb_(std::move(cb)) {}
    virtual ~ComEventHandler() = default;

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref_;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(Interface)) {
            *ppv = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

protected:
    Callback cb_;
    std::atomic<ULONG> ref_{1};
};

class ResourceRequestedHandler : public ComEventHandler<ICoreWebView2WebResourceRequestedEventHandler,
                                                        std::function<HRESULT(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*)>> {
public:
    using ComEventHandler::ComEventHandler;
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2WebResourceRequestedEventArgs* args) override {
        return cb_(sender, args);
    }
};

class NavigationStartingHandler : public ComEventHandler<ICoreWebView2NavigationStartingEventHandler,
                                                         std::function<HRESULT(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*)>> {
public:
    using ComEventHandler::ComEventHandler;
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2NavigationStartingEventArgs* args) override {
        return cb_(sender, args);
    }
};

} // namespace

WindowsView::WindowsView() = default;

WindowsView::~WindowsView() {
    if (webview_) {
        webview_destroy(static_cast<webview_t>(webview_));
        webview_ = nullptr;
    }
}

bool WindowsView::is_webview2_runtime_installed() {
    const wchar_t* keys[] = {
        L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
        L"SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"
    };
    const HKEY roots[] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
    for (HKEY root : roots) {
        for (const wchar_t* subkey : keys) {
            wchar_t pv[128] = {};
            DWORD size = sizeof(pv);
            if (RegGetValueW(root, subkey, L"pv", RRF_RT_REG_SZ, nullptr, pv, &size) == ERROR_SUCCESS &&
                pv[0] != L'\0' && wcscmp(pv, L"0.0.0.0") != 0) {
                return true;
            }
        }
    }
    return false;
}

bool WindowsView::create(const std::string& title, int width, int height, bool debug,
                         const std::string& public_dir, const std::string& app_origin) {
    if (!is_webview2_runtime_installed()) {
        MessageBoxW(nullptr,
                    L"Microsoft Edge WebView2 Runtime is not installed.\n\n"
                    L"Please install WebView2 Runtime from https://developer.microsoft.com/microsoft-edge/webview2/ and relaunch.",
                    L"Triad — Missing WebView2 Runtime",
                    MB_ICONERROR | MB_OK);
        return false;
    }

    public_dir_ = public_dir;
    app_origin_ = app_origin;

    webview_t w = webview_create(debug ? 1 : 0, nullptr);
    if (!w) {
        std::fprintf(stderr, "[triad-windows] webview_create failed\n");
        return false;
    }
    webview_ = w;

    set_title(title);
    set_size(width, height, SizeHint::None);

    // Bind the single low-level bridge entrypoint used by triad.js.
    webview_bind(w, "__triadNativeSend", [](const char* seq, const char* req, void* arg) {
        auto* self = static_cast<WindowsView*>(arg);
        std::string raw_envelope;
        try {
            auto parsed = nlohmann::json::parse(req);
            if (parsed.is_array() && !parsed.empty() && parsed[0].is_string()) {
                raw_envelope = parsed[0].get<std::string>();
            }
        } catch (...) {
        }
        std::string origin = self->current_origin();
        webview_return(static_cast<webview_t>(self->webview_), seq, 0, "null");
        if (!raw_envelope.empty() && self->message_handler_) {
            self->message_handler_(raw_envelope, origin);
        }
    }, this);

    setup_webview2_hooks();
    return true;
}

void WindowsView::setup_webview2_hooks() {
    auto* w = static_cast<webview_t>(webview_);
    auto* controller = static_cast<ICoreWebView2Controller*>(
        webview_get_native_handle(w, WEBVIEW_NATIVE_HANDLE_KIND_BROWSER_CONTROLLER));
    if (!controller) {
        std::fprintf(stderr, "[triad-windows] Could not obtain ICoreWebView2Controller\n");
        return;
    }

    ICoreWebView2* core = nullptr;
    if (FAILED(controller->get_CoreWebView2(&core)) || !core) {
        std::fprintf(stderr, "[triad-windows] get_CoreWebView2 failed\n");
        return;
    }

    // Intercept https://app.example/* to serve app/public/ directly with no TCP port.
    std::wstring filter = utf8_to_wide(app_origin_);
    if (!filter.empty() && filter.back() != L'/') filter.push_back(L'/');
    filter += L"*";
    core->AddWebResourceRequestedFilter(filter.c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);

    EventRegistrationToken req_token{};
    auto* req_handler = new ResourceRequestedHandler([this](ICoreWebView2* sender, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
        ICoreWebView2WebResourceRequest* req = nullptr;
        if (FAILED(args->get_Request(&req)) || !req) return S_OK;

        LPWSTR uri_raw = nullptr;
        req->get_Uri(&uri_raw);
        std::string uri = uri_raw ? wide_to_utf8(uri_raw) : "";
        if (uri_raw) CoTaskMemFree(uri_raw);
        req->Release();

        std::string origin_prefix = app_origin_;
        if (!origin_prefix.empty() && origin_prefix.back() != '/') origin_prefix.push_back('/');
        if (uri.rfind(origin_prefix, 0) != 0) {
            return S_OK;
        }

        std::string rel = uri.substr(origin_prefix.size());
        auto qpos = rel.find_first_of("?#");
        if (qpos != std::string::npos) rel = rel.substr(0, qpos);
        if (rel.empty() || rel.back() == '/') rel += "index.html";

        std::filesystem::path base = std::filesystem::weakly_canonical(public_dir_);
        std::filesystem::path target = std::filesystem::weakly_canonical(base / rel);

        // Prevent path traversal outside public_dir_.
        std::string base_s = base.string();
        std::string target_s = target.string();
        bool inside = (target_s.rfind(base_s, 0) == 0);

        ICoreWebView2Environment* env = nullptr;
        ICoreWebView2_2* core2 = nullptr;
        if (SUCCEEDED(sender->QueryInterface(IID_PPV_ARGS(&core2))) && core2) {
            core2->get_Environment(&env);
            core2->Release();
        }
        if (!env) return S_OK;

        ICoreWebView2WebResourceResponse* resp = nullptr;
        if (inside && std::filesystem::is_regular_file(target)) {
            std::ifstream ifs(target, std::ios::binary);
            std::vector<char> bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            IStream* stream = SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<UINT>(bytes.size()));

            std::string mime = mime_type_for(target);
            std::string headers =
                "Content-Type: " + mime + "\r\n"
                "Content-Security-Policy: default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'none'\r\n"
                "X-Content-Type-Options: nosniff\r\n"
                "Cache-Control: no-store";
            std::wstring wheaders = utf8_to_wide(headers);
            env->CreateWebResourceResponse(stream, 200, L"OK", wheaders.c_str(), &resp);
            if (stream) stream->Release();
        } else {
            const char* body = "Not Found";
            IStream* stream = SHCreateMemStream(reinterpret_cast<const BYTE*>(body), static_cast<UINT>(strlen(body)));
            env->CreateWebResourceResponse(stream, 404, L"Not Found", L"Content-Type: text/plain; charset=utf-8", &resp);
            if (stream) stream->Release();
        }

        if (resp) {
            args->put_Response(resp);
            resp->Release();
        }
        env->Release();
        return S_OK;
    });
    core->add_WebResourceRequested(req_handler, &req_token);
    req_handler->Release();

    // Open external links in the system browser instead of inside the app WebView.
    EventRegistrationToken nav_token{};
    auto* nav_handler = new NavigationStartingHandler([this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
        LPWSTR uri_raw = nullptr;
        args->get_Uri(&uri_raw);
        std::string uri = uri_raw ? wide_to_utf8(uri_raw) : "";
        if (uri_raw) CoTaskMemFree(uri_raw);

        std::string origin_prefix = app_origin_;
        if (!origin_prefix.empty() && origin_prefix.back() != '/') origin_prefix.push_back('/');
        if (!uri.empty() && uri.rfind(origin_prefix, 0) != 0 &&
            uri.rfind("data:", 0) != 0 && uri != "about:blank") {
            args->put_Cancel(TRUE);
            std::wstring wuri = utf8_to_wide(uri);
            ShellExecuteW(nullptr, L"open", wuri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return S_OK;
    });
    core->add_NavigationStarting(nav_handler, &nav_token);
    nav_handler->Release();

    core->Release();
}

std::string WindowsView::current_origin() const {
    if (!webview_) return "";
    auto* controller = static_cast<ICoreWebView2Controller*>(
        webview_get_native_handle(static_cast<webview_t>(webview_), WEBVIEW_NATIVE_HANDLE_KIND_BROWSER_CONTROLLER));
    if (!controller) return "";

    ICoreWebView2* core = nullptr;
    if (FAILED(controller->get_CoreWebView2(&core)) || !core) return "";

    LPWSTR src_raw = nullptr;
    core->get_Source(&src_raw);
    std::string src = src_raw ? wide_to_utf8(src_raw) : "";
    if (src_raw) CoTaskMemFree(src_raw);
    core->Release();

    return extract_origin(src);
}

void WindowsView::set_title(const std::string& title) {
    if (webview_) webview_set_title(static_cast<webview_t>(webview_), title.c_str());
}

void WindowsView::set_size(int width, int height, SizeHint hint) {
    if (webview_) webview_set_size(static_cast<webview_t>(webview_), width, height, static_cast<webview_hint_t>(hint));
}

void WindowsView::navigate(const std::string& url) {
    if (webview_) webview_navigate(static_cast<webview_t>(webview_), url.c_str());
}

void WindowsView::set_html(const std::string& html) {
    if (webview_) webview_set_html(static_cast<webview_t>(webview_), html.c_str());
}

void WindowsView::eval(const std::string& js) {
    if (webview_) webview_eval(static_cast<webview_t>(webview_), js.c_str());
}

void WindowsView::inject_script(const std::string& js) {
    if (webview_) webview_init(static_cast<webview_t>(webview_), js.c_str());
}

void WindowsView::dispatch(std::function<void()> fn) {
    if (!webview_ || closed_.load()) return;
    auto* heap_fn = new std::function<void()>(std::move(fn));
    webview_dispatch(static_cast<webview_t>(webview_), [](webview_t, void* arg) {
        auto* f = static_cast<std::function<void()>*>(arg);
        if (f && *f) (*f)();
        delete f;
    }, heap_fn);
}

void WindowsView::close() {
    if (closed_.exchange(true)) return;
    if (webview_) webview_terminate(static_cast<webview_t>(webview_));
}

void WindowsView::set_message_handler(BridgeMessageHandler handler) {
    message_handler_ = std::move(handler);
}

void WindowsView::set_close_handler(CloseHandler handler) {
    close_handler_ = std::move(handler);
}

void WindowsView::run() {
    if (!webview_) return;
    webview_run(static_cast<webview_t>(webview_));
    closed_.store(true);
    if (close_handler_) close_handler_();
}

} // namespace triad
