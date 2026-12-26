#pragma once

#ifdef __OBJC__
#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>

@interface TriadBridgeController : NSObject <WKURLSchemeHandler, WKScriptMessageHandlerWithReply, WKNavigationDelegate>

@property (nonatomic, weak) WKWebView* webView;

- (instancetype)initWithAppDir:(NSString*)appDir dataDir:(NSString*)dataDir;
- (void)start;
- (void)emitLifecycleEvent:(NSString*)event;
- (void)shutdown;

@end
#endif
