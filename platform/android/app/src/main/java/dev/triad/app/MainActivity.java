package dev.triad.app;

import android.app.Activity;
import android.content.Intent;
import android.content.res.AssetManager;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;

public class MainActivity extends Activity {
    private static final String TAG = "TriadAndroid";
    private static final String APP_ORIGIN = "https://app.example/";
    private static final String APP_VERSION_MARKER = "0.1.0";

    private WebView webView;
    private Handler mainHandler;
    private File appDir;
    private String triadJs = "";

    public native void nativeAttachView(MainActivity activity);
    public native void nativeDetachView();
    public native void nativeStart(String appDir, String dataDir);
    public native void nativeOnBridgeMessage(String rawJson, String origin);
    public native void nativeOnLifecycleEvent(String event);

    static {
        System.loadLibrary("php");
        System.loadLibrary("triad_android");
    }

    private final class BridgeObject {
        @JavascriptInterface
        public void send(final String rawJson) {
            mainHandler.post(() -> {
                String currentUrl = webView != null ? webView.getUrl() : "";
                String origin = "";
                if (currentUrl != null && currentUrl.startsWith(APP_ORIGIN)) {
                    origin = APP_ORIGIN;
                }
                nativeOnBridgeMessage(rawJson, origin);
            });
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        mainHandler = new Handler(Looper.getMainLooper());
        appDir = new File(getFilesDir(), "app");
        File dataDir = new File(getFilesDir(), "data");
        dataDir.mkdirs();

        extractAssetsIfNeeded();
        triadJs = readFileText(new File(getFilesDir(), "triad.js"));

        webView = new WebView(this);
        WebSettings settings = webView.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(false);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);

        webView.addJavascriptInterface(new BridgeObject(), "__triadAndroidBridge");
        webView.setWebViewClient(new WebViewClient() {
            @Override
            public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
                Uri uri = request.getUrl();
                if (uri != null && "https".equals(uri.getScheme()) && "app.example".equals(uri.getHost())) {
                    String path = uri.getPath();
                    if (path == null || path.isEmpty() || "/".equals(path)) {
                        path = "/index.html";
                    }
                    File target = new File(new File(appDir, "public"), path.substring(1));
                    try {
                        String base = new File(appDir, "public").getCanonicalPath();
                        String resolved = target.getCanonicalPath();
                        if (resolved.startsWith(base) && target.isFile()) {
                            Map<String, String> headers = new HashMap<>();
                            headers.put("Content-Security-Policy",
                                    "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'none'");
                            headers.put("X-Content-Type-Options", "nosniff");
                            return new WebResourceResponse(mimeType(resolved), "UTF-8", 200, "OK", headers, new FileInputStream(target));
                        }
                    } catch (IOException ignored) {
                    }
                    return new WebResourceResponse("text/plain", "UTF-8", 404, "Not Found", null,
                            new ByteArrayInputStream("Not Found".getBytes(StandardCharsets.UTF_8)));
                }
                return super.shouldInterceptRequest(view, request);
            }

            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                Uri uri = request.getUrl();
                if (uri != null && ("app.example".equals(uri.getHost()))) {
                    return false;
                }
                if (uri != null) {
                    Intent intent = new Intent(Intent.ACTION_VIEW, uri);
                    startActivity(intent);
                }
                return true;
            }

            @Override
            public void onPageFinished(WebView view, String url) {
                if (url != null && url.startsWith(APP_ORIGIN)) {
                    String shim = "if(!window.__triadNativeSend){window.__triadNativeSend=function(s){window.__triadAndroidBridge.send(s);};}\n" + triadJs;
                    view.evaluateJavascript(shim, null);
                }
            }
        });

        setContentView(webView);
        nativeAttachView(this);
        nativeStart(appDir.getAbsolutePath(), dataDir.getAbsolutePath());
        nativeOnLifecycleEvent("ready");
    }

    @Override
    protected void onPause() {
        super.onPause();
        nativeOnLifecycleEvent("pause");
    }

    @Override
    protected void onResume() {
        super.onResume();
        nativeOnLifecycleEvent("resume");
    }

    @Override
    public void onBackPressed() {
        nativeOnLifecycleEvent("back");
        if (webView != null && webView.canGoBack()) {
            webView.goBack();
        } else {
            super.onBackPressed();
        }
    }

    @Override
    protected void onDestroy() {
        nativeDetachView();
        if (webView != null) {
            webView.destroy();
            webView = null;
        }
        super.onDestroy();
    }

    // Called from native threads via JNI (always marshaled to UI thread via Handler.post)
    public void onSetTitle(final String title) {
        mainHandler.post(() -> setTitle(title));
    }

    public void onNavigate(final String url) {
        mainHandler.post(() -> {
            if (webView != null) webView.loadUrl(url);
        });
    }

    public void onSetHtml(final String html) {
        mainHandler.post(() -> {
            if (webView != null) webView.loadDataWithBaseURL(APP_ORIGIN, html, "text/html", "UTF-8", null);
        });
    }

    public void onEval(final String js) {
        mainHandler.post(() -> {
            if (webView != null) webView.evaluateJavascript(js, null);
        });
    }

    public void onClose() {
        mainHandler.post(this::finish);
    }

    private void extractAssetsIfNeeded() {
        File marker = new File(getFilesDir(), ".triad_version");
        if (marker.exists() && APP_VERSION_MARKER.equals(readFileText(marker).trim())) {
            return;
        }
        copyAssetTree("app", appDir);
        copyAssetFile("triad.js", new File(getFilesDir(), "triad.js"));
        try (FileOutputStream fos = new FileOutputStream(marker)) {
            fos.write(APP_VERSION_MARKER.getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            Log.e(TAG, "Failed to write version marker", e);
        }
    }

    private void copyAssetTree(String assetPath, File destDir) {
        AssetManager am = getAssets();
        try {
            String[] entries = am.list(assetPath);
            if (entries == null || entries.length == 0) {
                copyAssetFile(assetPath, destDir);
                return;
            }
            destDir.mkdirs();
            for (String entry : entries) {
                copyAssetTree(assetPath + "/" + entry, new File(destDir, entry));
            }
        } catch (IOException e) {
            Log.e(TAG, "copyAssetTree failed for " + assetPath, e);
        }
    }

    private void copyAssetFile(String assetPath, File destFile) {
        File parent = destFile.getParentFile();
        if (parent != null) parent.mkdirs();
        try (InputStream in = getAssets().open(assetPath);
             FileOutputStream out = new FileOutputStream(destFile)) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
            }
        } catch (IOException e) {
            Log.e(TAG, "copyAssetFile failed for " + assetPath, e);
        }
    }

    private static String readFileText(File f) {
        if (!f.isFile()) return "";
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] data = in.readAllBytes();
            return new String(data, StandardCharsets.UTF_8);
        } catch (IOException e) {
            return "";
        }
    }

    private static String mimeType(String path) {
        String lower = path.toLowerCase();
        if (lower.endsWith(".html")) return "text/html";
        if (lower.endsWith(".js")) return "application/javascript";
        if (lower.endsWith(".css")) return "text/css";
        if (lower.endsWith(".json")) return "application/json";
        if (lower.endsWith(".png")) return "image/png";
        if (lower.endsWith(".svg")) return "image/svg+xml";
        return "application/octet-stream";
    }
}
