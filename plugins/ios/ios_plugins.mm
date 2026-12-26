#include "ios_plugins.hpp"

#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <sys/utsname.h>

@interface TriadDocumentPickerDelegate : NSObject <UIDocumentPickerDelegate, UIAdaptivePresentationControllerDelegate>
@property (nonatomic, copy) void (^completion)(NSString* _Nullable path, BOOL cancelled);
@end

static NSMutableSet<TriadDocumentPickerDelegate*>* g_triad_active_pickers = nil;

@implementation TriadDocumentPickerDelegate {
    BOOL _finished;
}

- (void)finishWithPath:(NSString* _Nullable)path cancelled:(BOOL)cancelled {
    if (_finished) return;
    _finished = YES;
    void (^cb)(NSString* _Nullable, BOOL) = self.completion;
    self.completion = nil;
    if (g_triad_active_pickers) {
        [g_triad_active_pickers removeObject:self];
    }
    if (cb) {
        cb(path, cancelled);
    }
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    NSURL* first = urls.firstObject;
    [self finishWithPath:first ? first.path : nil cancelled:(first == nil)];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller {
    [self finishWithPath:nil cancelled:YES];
}

- (void)presentationControllerDidDismiss:(UIPresentationController*)presentationController {
    [self finishWithPath:nil cancelled:YES];
}

@end

namespace triad {

namespace {

UIViewController* top_view_controller() {
    UIWindow* keyWindow = nil;
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
        if ([scene isKindOfClass:[UIWindowScene class]] && scene.activationState == UISceneActivationStateForegroundActive) {
            UIWindowScene* ws = (UIWindowScene*)scene;
            for (UIWindow* w in ws.windows) {
                if (w.isKeyWindow) {
                    keyWindow = w;
                    break;
                }
            }
        }
    }
    UIViewController* vc = keyWindow.rootViewController;
    while (vc.presentedViewController) {
        vc = vc.presentedViewController;
    }
    return vc;
}

NSString* ns(const std::string& s) {
    return [NSString stringWithUTF8String:s.c_str()] ?: @"";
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
        struct utsname info{};
        uname(&info);
        dispatch_async(dispatch_get_main_queue(), ^{
            UIDevice* dev = UIDevice.currentDevice;
            cb(json{
                {"platform", "ios"},
                {"model", std::string(dev.model.UTF8String ?: "iPhone")},
                {"name", std::string(dev.name.UTF8String ?: "iOS")},
                {"osVersion", std::string(dev.systemVersion.UTF8String ?: "")},
                {"machine", std::string(info.machine)}
            }, nullptr);
        });
    }
};

// 2. clipboard
class ClipboardPlugin final : public IPlugin {
public:
    std::string name() const override { return "clipboard"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method == "read") {
            dispatch_async(dispatch_get_main_queue(), ^{
                NSString* text = UIPasteboard.generalPasteboard.string ?: @"";
                cb(std::string(text.UTF8String ?: ""), nullptr);
            });
            return;
        }
        if (method == "write") {
            if (!args.contains("text") || !args["text"].is_string()) {
                cb(nullptr, json{{"code", "INVALID_ARGS"}, {"message", "clipboard.write requires string 'text'"}});
                return;
            }
            std::string text = args["text"].get<std::string>();
            dispatch_async(dispatch_get_main_queue(), ^{
                UIPasteboard.generalPasteboard.string = ns(text);
                cb(true, nullptr);
            });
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
        std::string title = args.value("title", "Triad");
        std::string message = args.value("message", "");
        if (method != "alert" && method != "confirm") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "dialog." + method}});
            return;
        }
        bool is_confirm = (method == "confirm");
        PluginCallback cb_copy = std::move(cb);
        dispatch_async(dispatch_get_main_queue(), ^{
            UIViewController* vc = top_view_controller();
            if (!vc) {
                cb_copy(nullptr, json{{"code", "NO_VIEW_CONTROLLER"}, {"message", "No active UIViewController"}});
                return;
            }
            UIAlertController* alert = [UIAlertController alertControllerWithTitle:ns(title)
                                                                           message:ns(message)
                                                                    preferredStyle:UIAlertControllerStyleAlert];
            if (is_confirm) {
                [alert addAction:[UIAlertAction actionWithTitle:@"No" style:UIAlertActionStyleCancel handler:^(UIAlertAction*) {
                    cb_copy(false, nullptr);
                }]];
                [alert addAction:[UIAlertAction actionWithTitle:@"Yes" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
                    cb_copy(true, nullptr);
                }]];
            } else {
                [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
                    cb_copy(true, nullptr);
                }]];
            }
            [vc presentViewController:alert animated:YES completion:nil];
        });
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
        std::string type = args.value("type", "all");
        PluginCallback cb_copy = std::move(cb);
        dispatch_async(dispatch_get_main_queue(), ^{
            UIViewController* vc = top_view_controller();
            if (!vc) {
                cb_copy(nullptr, json{{"code", "NO_VIEW_CONTROLLER"}, {"message", "No active UIViewController"}});
                return;
            }
            NSArray<UTType*>* types = (type == "image") ? @[UTTypeImage] : @[UTTypeItem];
            UIDocumentPickerViewController* picker =
                [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:YES];
            picker.allowsMultipleSelection = NO;

            TriadDocumentPickerDelegate* delegate = [[TriadDocumentPickerDelegate alloc] init];
            if (!g_triad_active_pickers) {
                g_triad_active_pickers = [[NSMutableSet alloc] init];
            }
            [g_triad_active_pickers addObject:delegate];
            delegate.completion = ^(NSString* _Nullable path, BOOL cancelled) {
                if (cancelled || !path) {
                    cb_copy(json{{"cancelled", true}, {"path", nullptr}}, nullptr);
                } else {
                    cb_copy(json{{"cancelled", false}, {"path", std::string(path.UTF8String ?: "")}}, nullptr);
                }
            };
            picker.delegate = delegate;
            picker.presentationController.delegate = delegate;
            [vc presentViewController:picker animated:YES completion:nil];
        });
    }
};

// 5. openUrl (enforces http:// and https:// only)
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
        PluginCallback cb_copy = std::move(cb);
        dispatch_async(dispatch_get_main_queue(), ^{
            NSURL* u = [NSURL URLWithString:ns(url)];
            if (!u) {
                cb_copy(nullptr, json{{"code", "INVALID_URL"}, {"message", "Malformed URL"}});
                return;
            }
            [UIApplication.sharedApplication openURL:u options:@{} completionHandler:^(BOOL success) {
                if (success) {
                    cb_copy(true, nullptr);
                } else {
                    cb_copy(nullptr, json{{"code", "OPEN_FAILED"}, {"message", "UIApplication.openURL returned NO"}});
                }
            }];
        });
    }
};

// 6. notification
class NotificationPlugin final : public IPlugin {
public:
    std::string name() const override { return "notification"; }
    void invoke(const std::string& method, const json& args, PluginCallback cb) override {
        if (method != "show") {
            cb(nullptr, json{{"code", "UNKNOWN_METHOD"}, {"message", "notification." + method}});
            return;
        }
        std::string title = args.value("title", "Triad");
        std::string body = args.value("body", "");
        PluginCallback cb_copy = std::move(cb);
        UNUserNotificationCenter* center = UNUserNotificationCenter.currentNotificationCenter;
        [center requestAuthorizationWithOptions:(UNAuthorizationOptionAlert | UNAuthorizationOptionSound)
                              completionHandler:^(BOOL granted, NSError* error) {
            if (!granted || error) {
                cb_copy(nullptr, json{{"code", "PERMISSION_DENIED"}, {"message", "Notification permission denied"}});
                return;
            }
            UNMutableNotificationContent* content = [[UNMutableNotificationContent alloc] init];
            content.title = ns(title);
            content.body = ns(body);
            UNNotificationRequest* req = [UNNotificationRequest requestWithIdentifier:NSUUID.UUID.UUIDString
                                                                              content:content
                                                                              trigger:nil];
            [center addNotificationRequest:req withCompletionHandler:^(NSError* addErr) {
                if (addErr) {
                    cb_copy(nullptr, json{{"code", "NOTIFICATION_ERROR"}, {"message", std::string(addErr.localizedDescription.UTF8String ?: "error")}});
                } else {
                    cb_copy(true, nullptr);
                }
            }];
        }];
    }
};

} // namespace

void register_ios_v1_plugins(PluginRegistry& registry) {
    registry.register_plugin(std::make_unique<DeviceInfoPlugin>());
    registry.register_plugin(std::make_unique<ClipboardPlugin>());
    registry.register_plugin(std::make_unique<DialogPlugin>());
    registry.register_plugin(std::make_unique<FilePickerPlugin>());
    registry.register_plugin(std::make_unique<OpenUrlPlugin>());
    registry.register_plugin(std::make_unique<NotificationPlugin>());
}

} // namespace triad
