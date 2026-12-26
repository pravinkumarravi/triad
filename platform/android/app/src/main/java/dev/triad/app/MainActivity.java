package dev.triad.app;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.WindowInsets;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;

import androidx.webkit.JavaScriptReplyProxy;
import androidx.webkit.WebMessageCompat;
import androidx.webkit.WebViewCompat;
import androidx.webkit.WebViewFeature;

import org.json.JSONObject;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;

public class MainActivity extends Activity {
    private static final String TAG = "TriadAndroid";
    private static final String APP_ORIGIN = "https://app.example/";
    private static final String APP_ORIGIN_RULE = "https://app.example";
    private static final String APP_VERSION_MARKER = "0.1.0";
    private static final String NOTIF_CHANNEL_ID = "triad_default";
    private static final int REQ_FILE_PICKER = 4100;

    private WebView webView;
    private Handler mainHandler;
    private File appDir;
    private String triadJs = "";
    private String pendingFilePickerId = null;

    public native void nativeAttachView(MainActivity activity);
    public native void nativeDetachView();
    public native void nativeStart(String appDir, String dataDir);
    public native void nativeOnBridgeMessage(String rawJson, String origin);
    public native void nativeOnLifecycleEvent(String event);
    public native void nativeOnPluginResult(String reqId, String resultJson, String errorJson);

    static {
        System.loadLibrary("php");
        System.loadLibrary("triad_android");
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

        if (WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) {
            WebViewCompat.addWebMessageListener(
                    webView,
                    "__triadAndroidBridge",
                    Collections.singleton(APP_ORIGIN_RULE),
                    (WebView view, WebMessageCompat message, Uri sourceOrigin, boolean isMainFrame, JavaScriptReplyProxy replyProxy) -> {
                        if (!isMainFrame) {
                            Log.w(TAG, "Rejected bridge message from subframe");
                            return;
                        }
                        if (sourceOrigin == null
                                || !"https".equals(sourceOrigin.getScheme())
                                || !"app.example".equals(sourceOrigin.getHost())) {
                            Log.w(TAG, "Rejected bridge message from disallowed origin: " + sourceOrigin);
                            return;
                        }
                        String rawJson = message.getData();
                        if (rawJson != null) {
                            nativeOnBridgeMessage(rawJson, APP_ORIGIN);
                        }
                    });
        } else {
            Log.e(TAG, "WebViewFeature.WEB_MESSAGE_LISTENER is not supported by this WebView");
        }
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
                if (uri != null && "app.example".equals(uri.getHost())) {
                    return false;
                }
                if (uri != null) {
                    startActivity(new Intent(Intent.ACTION_VIEW, uri));
                }
                return true;
            }

            @Override
            public void onPageFinished(WebView view, String url) {
                if (url != null && url.startsWith(APP_ORIGIN)) {
                    String shim = "if(!window.__triadNativeSend){window.__triadNativeSend=function(s){window.__triadAndroidBridge.postMessage(s);};}\n" + triadJs;
                    view.evaluateJavascript(shim, null);
                }
            }
        });

        FrameLayout root = new FrameLayout(this);
        root.addView(webView, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                Insets bars = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
                return WindowInsets.CONSUMED;
            }
            v.setPadding(
                    insets.getSystemWindowInsetLeft(),
                    insets.getSystemWindowInsetTop(),
                    insets.getSystemWindowInsetRight(),
                    insets.getSystemWindowInsetBottom());
            return insets.consumeSystemWindowInsets();
        });
        setContentView(root);
        root.requestApplyInsets();
        nativeAttachView(this);
        nativeStart(appDir.getAbsolutePath(), dataDir.getAbsolutePath());
        nativeOnLifecycleEvent("ready");
    }

    // ---- Android v1 device plugins invoked from C++ PluginRegistry ----

    public void onInvokePlugin(final String reqId, final String plugin, final String method, final String argsJson) {
        mainHandler.post(() -> {
            try {
                JSONObject args = (argsJson == null || argsJson.isEmpty()) ? new JSONObject() : new JSONObject(argsJson);
                switch (plugin) {
                    case "deviceInfo":
                        handleDeviceInfo(reqId);
                        break;
                    case "clipboard":
                        handleClipboard(reqId, method, args);
                        break;
                    case "dialog":
                        handleDialog(reqId, method, args);
                        break;
                    case "filePicker":
                        handleFilePicker(reqId, args);
                        break;
                    case "openUrl":
                        handleOpenUrl(reqId, args);
                        break;
                    case "notification":
                        handleNotification(reqId, args);
                        break;
                    default:
                        sendPluginError(reqId, "UNKNOWN_PLUGIN", "Unknown Android plugin: " + plugin);
                }
            } catch (Exception e) {
                sendPluginError(reqId, "PLUGIN_EXCEPTION", e.getMessage() != null ? e.getMessage() : e.toString());
            }
        });
    }

    private void handleDeviceInfo(String reqId) throws Exception {
        JSONObject info = new JSONObject();
        info.put("platform", "android");
        info.put("manufacturer", Build.MANUFACTURER);
        info.put("model", Build.MODEL);
        info.put("sdkInt", Build.VERSION.SDK_INT);
        info.put("osVersion", Build.VERSION.RELEASE);
        info.put("arch", Build.SUPPORTED_ABIS.length > 0 ? Build.SUPPORTED_ABIS[0] : "unknown");
        nativeOnPluginResult(reqId, info.toString(), null);
    }

    private void handleClipboard(String reqId, String method, JSONObject args) {
        ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (cm == null) {
            sendPluginError(reqId, "CLIPBOARD_ERROR", "ClipboardManager unavailable");
            return;
        }
        if ("read".equals(method)) {
            String text = "";
            if (cm.hasPrimaryClip() && cm.getPrimaryClip() != null && cm.getPrimaryClip().getItemCount() > 0) {
                CharSequence cs = cm.getPrimaryClip().getItemAt(0).coerceToText(this);
                text = cs != null ? cs.toString() : "";
            }
            nativeOnPluginResult(reqId, JSONObject.quote(text), null);
            return;
        }
        if ("write".equals(method)) {
            String text = args.optString("text", "");
            cm.setPrimaryClip(ClipData.newPlainText("triad", text));
            nativeOnPluginResult(reqId, "true", null);
            return;
        }
        sendPluginError(reqId, "UNKNOWN_METHOD", "clipboard." + method);
    }

    private void handleDialog(String reqId, String method, JSONObject args) {
        String title = args.optString("title", "Triad");
        String message = args.optString("message", "");
        AlertDialog.Builder builder = new AlertDialog.Builder(this)
                .setTitle(title)
                .setMessage(message)
                .setCancelable(false);
        if ("alert".equals(method)) {
            builder.setPositiveButton("OK", (d, w) -> nativeOnPluginResult(reqId, "true", null));
            builder.show();
            return;
        }
        if ("confirm".equals(method)) {
            builder.setPositiveButton("Yes", (d, w) -> nativeOnPluginResult(reqId, "true", null))
                   .setNegativeButton("No", (d, w) -> nativeOnPluginResult(reqId, "false", null));
            builder.show();
            return;
        }
        sendPluginError(reqId, "UNKNOWN_METHOD", "dialog." + method);
    }

    private void handleFilePicker(String reqId, JSONObject args) {
        if (pendingFilePickerId != null) {
            sendPluginError(reqId, "BUSY", "A file picker request is already open");
            return;
        }
        pendingFilePickerId = reqId;
        String type = args.optString("type", "all");
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("image".equals(type) ? "image/*" : "*/*");
        startActivityForResult(intent, REQ_FILE_PICKER);
    }

    private void handleOpenUrl(String reqId, JSONObject args) {
        String url = args.optString("url", "");
        if (!url.startsWith("https://") && !url.startsWith("http://")) {
            sendPluginError(reqId, "DISALLOWED_SCHEME", "Only http:// and https:// URLs are allowed");
            return;
        }
        startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        nativeOnPluginResult(reqId, "true", null);
    }

    private void handleNotification(String reqId, JSONObject args) {
        if (Build.VERSION.SDK_INT >= 33 &&
                checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            sendPluginError(reqId, "PERMISSION_DENIED", "POST_NOTIFICATIONS permission not granted");
            return;
        }
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm == null) {
            sendPluginError(reqId, "NOTIFICATION_ERROR", "NotificationManager unavailable");
            return;
        }
        NotificationChannel channel = new NotificationChannel(
                NOTIF_CHANNEL_ID, "Triad Notifications", NotificationManager.IMPORTANCE_DEFAULT);
        nm.createNotificationChannel(channel);

        Notification notification = new Notification.Builder(this, NOTIF_CHANNEL_ID)
                .setContentTitle(args.optString("title", "Triad"))
                .setContentText(args.optString("body", ""))
                .setSmallIcon(android.R.drawable.ic_dialog_info)
                .build();
        nm.notify((int) (System.currentTimeMillis() & 0x7FFFFFFF), notification);
        nativeOnPluginResult(reqId, "true", null);
    }

    private void sendPluginError(String reqId, String code, String message) {
        try {
            JSONObject err = new JSONObject();
            err.put("code", code);
            err.put("message", message);
            nativeOnPluginResult(reqId, null, err.toString());
        } catch (Exception ignored) {
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_FILE_PICKER && pendingFilePickerId != null) {
            String reqId = pendingFilePickerId;
            pendingFilePickerId = null;
            try {
                JSONObject res = new JSONObject();
                if (resultCode == RESULT_OK && data != null && data.getData() != null) {
                    res.put("cancelled", false);
                    res.put("path", data.getData().toString());
                } else {
                    res.put("cancelled", true);
                    res.put("path", JSONObject.NULL);
                }
                nativeOnPluginResult(reqId, res.toString(), null);
            } catch (Exception e) {
                sendPluginError(reqId, "FILE_PICKER_ERROR", e.getMessage() != null ? e.getMessage() : e.toString());
            }
        }
    }

    // ---- Activity lifecycle ----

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
