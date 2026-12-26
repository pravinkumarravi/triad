#import "TriadBridge.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "ios_plugins.hpp"
#include "triad/engine.hpp"
#include "triad/php_host.hpp"
#include "triad/platform_view.hpp"
#include "triad/plugin.hpp"
#include "triad/runtime.hpp"

namespace {

static NSString* const kAppOrigin = @"app://local/";

NSString* mimeTypeForPath(NSString* path) {
    NSString* ext = path.pathExtension.lowercaseString;
    if ([ext isEqualToString:@"html"] || [ext isEqualToString:@"htm"]) return @"text/html";
    if ([ext isEqualToString:@"js"] || [ext isEqualToString:@"mjs"])   return @"application/javascript";
    if ([ext isEqualToString:@"css"])  return @"text/css";
    if ([ext isEqualToString:@"json"]) return @"application/json";
    if ([ext isEqualToString:@"png"])  return @"image/png";
    if ([ext isEqualToString:@"svg"])  return @"image/svg+xml";
    return @"application/octet-stream";
}

class IOSView final : public triad::IPlatformView {
public:
    __weak TriadBridgeController* controller = nil;

    bool create(const std::string&, int, int, bool, const std::string&, const std::string&) override { return true; }
    void set_title(const std::string&) override {}
    void set_size(int, int, triad::SizeHint) override { /* no-op on mobile per SPEC.md */ }

    void navigate(const std::string& url) override {
        NSString* nsUrl = [NSString stringWithUTF8String:url.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{
            NSURL* u = [NSURL URLWithString:nsUrl];
            if (u && controller.webView) {
                [controller.webView loadRequest:[NSURLRequest requestWithURL:u]];
            }
        });
    }

    void set_html(const std::string& html) override {
        NSString* nsHtml = [NSString stringWithUTF8String:html.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (controller.webView) {
                [controller.webView loadHTMLString:nsHtml baseURL:[NSURL URLWithString:kAppOrigin]];
            }
        });
    }

    void eval(const std::string& js) override {
        NSString* nsJs = [NSString stringWithUTF8String:js.c_str()];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (controller.webView) {
                [controller.webView evaluateJavaScript:nsJs completionHandler:nil];
            }
        });
    }

    void inject_script(const std::string&) override {}

    void dispatch(std::function<void()> fn) override {
        if (!fn) return;
        auto block_fn = std::move(fn);
        dispatch_async(dispatch_get_main_queue(), ^{
            block_fn();
        });
    }

    void close() override {}
    void set_message_handler(triad::BridgeMessageHandler h) override { msg_handler_ = std::move(h); }
    void set_close_handler(triad::CloseHandler h) override { close_handler_ = std::move(h); }
    void run() override {}

    void deliver(const std::string& raw, const std::string& origin) {
        if (msg_handler_) msg_handler_(raw, origin);
    }

private:
    triad::BridgeMessageHandler msg_handler_;
    triad::CloseHandler close_handler_;
};

} // namespace

@implementation TriadBridgeController {
    NSString* _appDir;
    NSString* _dataDir;
    std::unique_ptr<triad::Engine> _engine;
    std::unique_ptr<IOSView> _view;
    std::unique_ptr<triad::RuntimeHost> _runtime;
    std::unique_ptr<triad::PhpHost> _php;
    std::unique_ptr<triad::PluginRegistry> _plugins;
    std::atomic<bool> _started;
}

- (instancetype)initWithAppDir:(NSString*)appDir dataDir:(NSString*)dataDir {
    self = [super init];
    if (self) {
        _appDir = [appDir copy];
        _dataDir = [dataDir copy];
        _started.store(false);
    }
    return self;
}

- (void)start {
    if (_started.exchange(true)) return;

    _engine = std::make_unique<triad::Engine>("app://local/");
    _view = std::make_unique<IOSView>();
    _view->controller = self;
    _runtime = std::make_unique<triad::RuntimeHost>(*_engine);
    _php = std::make_unique<triad::PhpHost>(*_engine, *_view, _appDir.UTF8String, _dataDir.UTF8String);
    _plugins = std::make_unique<triad::PluginRegistry>();
    triad::register_ios_v1_plugins(*_plugins);

    __weak TriadBridgeController* weakSelf = self;
    _engine->set_runtime_sender([weakSelf](triad::Message m) {
        TriadBridgeController* strong = weakSelf;
        if (strong && strong->_runtime) strong->_runtime->enqueue(std::move(m));
    });
    _engine->set_php_sender([weakSelf](triad::Message m) {
        TriadBridgeController* strong = weakSelf;
        if (strong && strong->_php) strong->_php->enqueue(std::move(m));
    });
    _engine->set_device_sender([weakSelf](triad::Message m) {
        TriadBridgeController* strong = weakSelf;
        if (!strong || !strong->_plugins) return;
        std::string id = m.id;
        std::string method = m.method;
        strong->_plugins->dispatch(method, m.payload, [weakSelf, id, method](const triad::json& res, const triad::json& err) {
            TriadBridgeController* s = weakSelf;
            if (!s || !s->_engine) return;
            triad::Message reply;
            reply.id = id;
            reply.from = triad::Endpoint::Device;
            reply.to = triad::Endpoint::Runtime;
            reply.kind = triad::MessageKind::Response;
            reply.method = method;
            reply.payload = res;
            reply.error = err;
            s->_engine->post_to_runtime(std::move(reply));
        });
    });
    _engine->set_ui_sender([weakSelf](triad::Message m) {
        TriadBridgeController* strong = weakSelf;
        if (strong && strong->_view) {
            std::string payload = triad::message_to_json(m).dump();
            if (m.id == "smoke_php_greet" || m.id == "smoke_device_info") {
                NSLog(@"[TriadIOS] SMOKE_REPLY id=%s payload=%s", m.id.c_str(), payload.c_str());
            }
            strong->_view->eval("window.__triadOnMessage && window.__triadOnMessage(" + payload + ");");
        }
    });
    _view->set_message_handler([weakSelf](const std::string& raw, const std::string& origin) {
        TriadBridgeController* strong = weakSelf;
        if (strong && strong->_engine) strong->_engine->on_ui_bridge_message(raw, origin);
    });

    NSString* bridgePath = [_appDir stringByAppendingPathComponent:@"bridge.js"];
    _runtime->set_bridge_script(bridgePath.UTF8String);
    _runtime->start();
    _php->start();
}

- (void)emitLifecycleEvent:(NSString*)event {
    if (!_engine) return;
    triad::Message m;
    m.id = std::string("lc_") + event.UTF8String;
    m.from = triad::Endpoint::Ui;
    m.to = triad::Endpoint::Runtime;
    m.kind = triad::MessageKind::Event;
    m.method = event.UTF8String;
    m.payload = triad::json::object();
    _engine->post_to_runtime(std::move(m));
}

- (void)shutdown {
    if (_engine) _engine->request_shutdown();
    if (_php) _php->stop();
    if (_runtime) _runtime->stop();
}

#pragma mark - WKURLSchemeHandler (serves app://local/* with no TCP port)

- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {
    NSURL* url = urlSchemeTask.request.URL;
    NSString* relPath = url.path;
    if (!relPath || relPath.length == 0 || [relPath isEqualToString:@"/"]) {
        relPath = @"/index.html";
    }
    NSString* publicDir = [[_appDir stringByAppendingPathComponent:@"public"] stringByStandardizingPath];
    NSString* targetPath = [[publicDir stringByAppendingPathComponent:relPath] stringByStandardizingPath];

    BOOL allowed = [targetPath hasPrefix:publicDir] && [[NSFileManager defaultManager] fileExistsAtPath:targetPath];
    NSData* data = allowed ? [NSData dataWithContentsOfFile:targetPath] : nil;

    if (data) {
        NSDictionary* headers = @{
            @"Content-Type": mimeTypeForPath(targetPath),
            @"Content-Security-Policy": @"default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'none'",
            @"X-Content-Type-Options": @"nosniff"
        };
        NSHTTPURLResponse* resp = [[NSHTTPURLResponse alloc] initWithURL:url statusCode:200 HTTPVersion:@"HTTP/1.1" headerFields:headers];
        [urlSchemeTask didReceiveResponse:resp];
        [urlSchemeTask didReceiveData:data];
        [urlSchemeTask didFinish];
    } else {
        NSHTTPURLResponse* resp = [[NSHTTPURLResponse alloc] initWithURL:url statusCode:404 HTTPVersion:@"HTTP/1.1" headerFields:@{@"Content-Type": @"text/plain"}];
        [urlSchemeTask didReceiveResponse:resp];
        [urlSchemeTask didReceiveData:[@"Not Found" dataUsingEncoding:NSUTF8StringEncoding]];
        [urlSchemeTask didFinish];
    }
}

- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {
}

#pragma mark - WKScriptMessageHandlerWithReply (origin-checked bridge)

- (void)userContentController:(WKUserContentController*)userContentController
      didReceiveScriptMessage:(WKScriptMessage*)message
                 replyHandler:(void (^)(id _Nullable reply, NSString* _Nullable errorMessage))replyHandler {
    NSString* scheme = message.frameInfo.securityOrigin.protocol;
    NSString* host = message.frameInfo.securityOrigin.host;
    if (![scheme isEqualToString:@"app"] || ![host isEqualToString:@"local"]) {
        replyHandler(nil, @"Disallowed bridge origin");
        return;
    }
    if ([message.body isKindOfClass:[NSString class]] && _view) {
        NSString* raw = (NSString*)message.body;
        _view->deliver(raw.UTF8String, "app://local/");
    }
    replyHandler([NSNull null], nil);
}

#pragma mark - WKNavigationDelegate (open external links in Safari)

- (void)webView:(WKWebView*)webView
decidePolicyForNavigationAction:(WKNavigationAction*)navigationAction
decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler {
    NSURL* url = navigationAction.request.URL;
    if ([url.scheme isEqualToString:@"app"] && [url.host isEqualToString:@"local"]) {
        decisionHandler(WKNavigationActionPolicyAllow);
        return;
    }
    if ([url.absoluteString isEqualToString:@"about:blank"]) {
        decisionHandler(WKNavigationActionPolicyAllow);
        return;
    }
    [[UIApplication sharedApplication] openURL:url options:@{} completionHandler:nil];
    decisionHandler(WKNavigationActionPolicyCancel);
}

- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation {
    const char* smokeEnv = getenv("TRIAD_SMOKE_TEST");
    if (!smokeEnv || strcmp(smokeEnv, "1") != 0) return;
    if (!_engine) return;

    triad::Message greet;
    greet.id = "smoke_php_greet";
    greet.from = triad::Endpoint::Ui;
    greet.to = triad::Endpoint::Runtime;
    greet.kind = triad::MessageKind::Request;
    greet.method = "php.greet";
    greet.payload = triad::json{{"name", "iOS-CI"}};
    _engine->post_to_runtime(std::move(greet));

    triad::Message dev;
    dev.id = "smoke_device_info";
    dev.from = triad::Endpoint::Ui;
    dev.to = triad::Endpoint::Runtime;
    dev.kind = triad::MessageKind::Request;
    dev.method = "device.deviceInfo.get";
    dev.payload = triad::json::object();
    _engine->post_to_runtime(std::move(dev));
}

@end
