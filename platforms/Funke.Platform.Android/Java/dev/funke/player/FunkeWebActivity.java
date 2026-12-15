package dev.funke.player;

import android.Manifest;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.text.TextUtils;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * C# WebView.Open: a web page over the game with a bar to close it (privacy policy, help, sign-up pages). Links to
 * other apps (mailto:, tel:, store links) open those apps. Answers {"status": "closed"} when the user leaves.
 */
public final class FunkeWebActivity extends Activity {
    private static final String EXTRA_URL = "dev.funke.web.url";
    private static final String EXTRA_TITLE = "dev.funke.web.title";

    private WebView mWeb;
    private TextView mTitle;
    private int mId = -1;

    /** "&lt;id&gt;\n{"url", "title"}" -> "ok", or "error:noInternetPermission" when the manifest lacks INTERNET. */
    public static String open(String argument) {
        FunkeRequests.Request request = FunkeRequests.parse(argument);
        Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        if (activity.checkSelfPermission(Manifest.permission.INTERNET) != PackageManager.PERMISSION_GRANTED) return "error:noInternetPermission";
        Intent intent = new Intent(activity, FunkeWebActivity.class);
        intent.putExtra(EXTRA_URL, request.args.optString("url"));
        intent.putExtra(EXTRA_TITLE, request.args.optString("title"));
        intent.putExtra(FunkeRequestActivity.EXTRA_ID, request.id);
        activity.startActivity(intent);
        return "ok";
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        mId = getIntent().getIntExtra(FunkeRequestActivity.EXTRA_ID, -1);
        String fixedTitle = getIntent().getStringExtra(EXTRA_TITLE);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.WHITE);

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setBackgroundColor(Color.rgb(245, 245, 247));
        TextView close = new TextView(this);
        close.setText("✕");
        close.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20);
        close.setTextColor(Color.rgb(40, 40, 46));
        close.setGravity(Gravity.CENTER);
        close.setContentDescription(getString(android.R.string.cancel));
        close.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { finish(); }});
        int touch = dp(48);
        bar.addView(close, new LinearLayout.LayoutParams(touch, touch));
        mTitle = new TextView(this);
        mTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        mTitle.setTextColor(Color.rgb(40, 40, 46));
        mTitle.setSingleLine(true);
        mTitle.setEllipsize(TextUtils.TruncateAt.END);
        mTitle.setText(fixedTitle != null ? fixedTitle : "");
        LinearLayout.LayoutParams titleParams = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        titleParams.rightMargin = dp(16);
        bar.addView(mTitle, titleParams);
        root.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, touch));

        mWeb = new WebView(this);
        WebSettings settings = mWeb.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        final boolean keepTitle = fixedTitle != null && !fixedTitle.isEmpty();
        mWeb.setWebChromeClient(new WebChromeClient() {
            @Override public void onReceivedTitle(WebView view, String title) {
                if (!keepTitle) mTitle.setText(title);
            }
        });
        mWeb.setWebViewClient(new WebViewClient() {
            @Override public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                return openElsewhere(request.getUrl());
            }
        });
        root.addView(mWeb, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        // Edge-to-edge on Android 15+: keep the bar below the status bar and the page above the navigation bar.
        root.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override public WindowInsets onApplyWindowInsets(View view, WindowInsets insets) {
                if (Build.VERSION.SDK_INT >= 30) {
                    Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.ime());
                    view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
                } else {
                    view.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                        insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
                }
                return insets;
            }
        });
        setContentView(root);

        if (state != null) mWeb.restoreState(state);
        else mWeb.loadUrl(getIntent().getStringExtra(EXTRA_URL));
    }

    private boolean openElsewhere(Uri uri) {
        String scheme = uri.getScheme() != null ? uri.getScheme().toLowerCase(java.util.Locale.ROOT) : "";
        if (scheme.equals("http") || scheme.equals("https")) return false;
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, uri));
        } catch (ActivityNotFoundException e) {
            Log.w("Funke", "WebView: nothing opens " + uri);
        }
        return true;
    }

    private int dp(int value) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, getResources().getDisplayMetrics()));
    }

    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        mWeb.saveState(state);
    }

    @Override public void onBackPressed() {
        if (mWeb != null && mWeb.canGoBack()) mWeb.goBack();
        else super.onBackPressed();
    }

    @Override protected void onDestroy() {
        if (isFinishing() && mId >= 0) FunkeRequests.finish(mId, "closed");
        if (mWeb != null) {
            mWeb.stopLoading();
            mWeb.destroy();
            mWeb = null;
        }
        super.onDestroy();
    }
}
