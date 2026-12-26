import SwiftUI
import WebKit

struct TriadWebViewContainer: UIViewRepresentable {
    let bridge: TriadBridgeController

    func makeUIView(context: Context) -> WKWebView {
        let config = WKWebViewConfiguration()
        config.setURLSchemeHandler(bridge, forURLScheme: "app")
        config.userContentController.addScriptMessageHandler(bridge, contentWorld: .page, name: "triad")

        let shim = """
        window.__triadNativeSend = function(raw) {
          if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.triad) {
            window.webkit.messageHandlers.triad.postMessage(raw);
          }
        };
        """
        config.userContentController.addUserScript(
            WKUserScript(source: shim, injectionTime: .atDocumentStart, forMainFrameOnly: true)
        )

        if let sdkURL = Bundle.main.url(forResource: "triad", withExtension: "js"),
           let sdkJs = try? String(contentsOf: sdkURL, encoding: .utf8) {
            config.userContentController.addUserScript(
                WKUserScript(source: sdkJs, injectionTime: .atDocumentStart, forMainFrameOnly: true)
            )
        }

        let webView = WKWebView(frame: .zero, configuration: config)
        webView.navigationDelegate = bridge
        bridge.webView = webView
        bridge.start()
        return webView
    }

    func updateUIView(_ uiView: WKWebView, context: Context) {}
}

@main
struct TriadApp: App {
    @Environment(\.scenePhase) private var scenePhase
    private let bridge: TriadBridgeController

    init() {
        let appDir = Bundle.main.bundleURL.appendingPathComponent("app").path
        let docsDir = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask).first!.path
        self.bridge = TriadBridgeController(appDir: appDir, dataDir: docsDir)
    }

    var body: some Scene {
        WindowGroup {
            TriadWebViewContainer(bridge: bridge)
                .ignoresSafeArea()
        }
        .onChange(of: scenePhase) { phase in
            switch phase {
            case .active:
                bridge.emitLifecycleEvent("resume")
            case .background:
                bridge.emitLifecycleEvent("pause")
            default:
                break
            }
        }
    }
}
