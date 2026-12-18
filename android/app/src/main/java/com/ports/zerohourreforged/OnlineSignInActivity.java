/*
 * OnlineSignInActivity for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import org.json.JSONObject;
import org.json.JSONTokener;

/**
 * The site's own sign-in page, in a WebView, so the account the player signs in with can be handed
 * to the game.
 *
 * <p>A browser the launcher starts cannot be read: its cookies and its page belong to another app.
 * This view is the launcher's own, so when the site says who signed in the launcher can read the
 * account name and profile and write them into {@code GameSpyLogin.ini}, which is the file the
 * game's login screen reads.  The password is never read: the script looks at the player link and
 * at the value of the site's login field (an email or a nick), not at the password field.
 *
 * <p>The result is {@link #EXTRA_LOGIN} (the email or nick the player typed) and {@link #EXTRA_NICK}
 * (the profile name the site shows).  Cancel returns {@link #RESULT_CANCELED}.  Only zerohour.gg is
 * loaded here; every other link goes to the platform browser.
 */
public final class OnlineSignInActivity extends Activity {

    /** The page to open; the launcher passes the site's sign-in address. */
    public static final String EXTRA_START_URL = "com.ports.zerohourreforged.extra.START_URL";

    /** The email or nick the player signed in with. */
    public static final String EXTRA_LOGIN = "com.ports.zerohourreforged.extra.LOGIN";

    /** The profile name the site showed for the account, empty when it showed none. */
    public static final String EXTRA_NICK = "com.ports.zerohourreforged.extra.NICK";

    private static final String DEFAULT_URL = "https://zerohour.gg/sign-in";
    private static final String SITE_HOST = "zerohour.gg";
    private static final String LOGIN_STORAGE_KEY = "zh_launcher_login";
    private static final String SUBMITTED_STORAGE_KEY = "zh_launcher_submitted";

    /**
     * Reads the site's answer without touching the password field.  The submit listener is installed
     * on the sign-in page so the login the player typed survives the navigation to the signed-in
     * page; the player link is the site's own name for the account.
     */
    private static final String INSPECT_SCRIPT =
            "(function(){"
            + "try{"
            + "var signInPage=location.pathname.indexOf('sign-in')>=0;"
            + "if(signInPage){try{localStorage.removeItem('" + SUBMITTED_STORAGE_KEY + "');}catch(e){}}"
            + "var form=document.querySelector('form.form');"
            + "if(signInPage&&form&&!form.__zhLauncher){"
            + "form.__zhLauncher=true;"
            + "form.addEventListener('submit',function(){"
            + "var input=document.querySelector('#field-login');"
            + "if(input){try{localStorage.setItem('" + LOGIN_STORAGE_KEY + "',input.value||'');"
            + "localStorage.setItem('" + SUBMITTED_STORAGE_KEY + "','1');}catch(e){}}"
            + "});"
            + "}"
            + "var link=document.querySelector('a.player-link')||document.querySelector('a[href*=\"/player/\"]');"
            + "var href=link?link.href:'';"
            + "var nick='';"
            + "if(href){var m=href.match(/\\/player\\/([^\\/?#]+)/);if(m){try{nick=decodeURIComponent(m[1]);}catch(e){nick=m[1];}}}"
            + "if(!nick){nick=link?(link.textContent||'').replace(/\\s+/g,' ').trim():'';}"
            + "var signedIn=!!nick&&!/^sign in$/i.test(nick);"
            + "var login='';var submitted=false;"
            + "try{login=localStorage.getItem('" + LOGIN_STORAGE_KEY + "')||'';"
            + "submitted=localStorage.getItem('" + SUBMITTED_STORAGE_KEY + "')==='1';}catch(e){}"
            + "return JSON.stringify({signedIn:signedIn,nick:signedIn?nick:'',login:login,submitted:submitted,href:href});"
            + "}catch(e){return JSON.stringify({signedIn:false,nick:'',login:'',submitted:false,href:''});}"
            + "})()";

    private WebView webView;
    private ProgressBar progress;
    private boolean returning;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.WHITE);

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        int padding = Math.round(12 * getResources().getDisplayMetrics().density);
        bar.setPadding(padding, padding / 2, padding, padding / 2);
        bar.setBackgroundColor(Color.WHITE);

        TextView title = new TextView(this);
        title.setText(R.string.online_sign_in_title);
        title.setTextColor(Color.BLACK);
        title.setTextSize(16);
        bar.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button next = new Button(this);
        next.setText(R.string.online_sign_in_continue);
        next.setOnClickListener(v -> inspect(true));
        bar.addView(next, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        Button cancel = new Button(this);
        cancel.setText(R.string.online_sign_in_cancel);
        cancel.setOnClickListener(v -> cancel());
        bar.addView(cancel, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView note = new TextView(this);
        note.setText(R.string.online_sign_in_note);
        note.setTextColor(Color.DKGRAY);
        note.setTextSize(12);
        note.setPadding(padding, 0, padding, padding / 2);

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setIndeterminate(false);
        progress.setMax(100);
        progress.setVisibility(View.GONE);

        webView = new WebView(this);
        webView.setBackgroundColor(Color.WHITE);
        WebSettings settings = webView.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        settings.setDatabaseEnabled(true);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);
        settings.setAllowFileAccessFromFileURLs(false);
        settings.setAllowUniversalAccessFromFileURLs(false);
        settings.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
        settings.setMediaPlaybackRequiresUserGesture(true);
        settings.setSupportMultipleWindows(false);
        settings.setJavaScriptCanOpenWindowsAutomatically(false);
        CookieManager cookies = CookieManager.getInstance();
        cookies.setAcceptCookie(true);
        cookies.setAcceptThirdPartyCookies(webView, false);

        webView.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                Uri uri = request.getUrl();
                if (isSite(uri)) {
                    return false;
                }
                openOutside(uri);
                return true;
            }

            @Override
            public void onPageFinished(WebView view, String url) {
                progress.setVisibility(View.GONE);
                inspect(false);
            }
        });
        webView.setWebChromeClient(new WebChromeClient() {
            @Override
            public void onProgressChanged(WebView view, int newProgress) {
                progress.setVisibility(newProgress >= 100 ? View.GONE : View.VISIBLE);
                progress.setProgress(newProgress);
            }
        });

        FrameLayout frame = new FrameLayout(this);
        frame.addView(webView, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        root.addView(bar, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(note, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(progress, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(frame, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(root);

        String start = getIntent().getStringExtra(EXTRA_START_URL);
        String url = start == null ? DEFAULT_URL : start;
        webView.loadUrl(isSite(Uri.parse(url)) ? url : DEFAULT_URL);
    }

    /**
     * Asks the page who signed in.  A finished page hands over by itself once the site shows the
     * player; the Continue button is the fallback for a page whose header the script does not
     * recognise, and takes the login the player typed even when the header is unknown.
     */
    private void inspect(boolean manual) {
        if (webView == null || returning) {
            return;
        }
        webView.evaluateJavascript(INSPECT_SCRIPT, value -> {
            if (value == null || returning) {
                return;
            }
            try {
                Object parsed = new JSONTokener(value).nextValue();
                if (!(parsed instanceof String)) {
                    return;
                }
                JSONObject answer = new JSONObject((String) parsed);
                boolean signedIn = answer.optBoolean("signedIn");
                boolean submitted = answer.optBoolean("submitted");
                if (!signedIn && !(manual && submitted)) {
                    return;
                }
                String nick = signedIn ? answer.optString("nick").trim() : "";
                String login = answer.optString("login").trim();
                if (login.isEmpty() && signedIn) {
                    login = nick;
                }
                if (!OnlineAccountFile.isWritableLogin(login)) {
                    login = OnlineAccountFile.isWritableLogin(nick) ? nick : "";
                }
                if (login.isEmpty()) {
                    return;
                }
                handOver(login, nick);
            } catch (Exception ignored) {
                // A page the script cannot read is a page the player can still use; the next page
                // finish asks again.
            }
        });
    }

    private void handOver(String login, String nick) {
        returning = true;
        CookieManager.getInstance().flush();
        Intent result = new Intent();
        result.putExtra(EXTRA_LOGIN, login);
        result.putExtra(EXTRA_NICK, nick);
        setResult(RESULT_OK, result);
        finish();
    }

    private void cancel() {
        returning = true;
        setResult(RESULT_CANCELED);
        finish();
    }

    private static boolean isSite(Uri uri) {
        if (uri == null || !"https".equalsIgnoreCase(uri.getScheme())) {
            return false;
        }
        String host = uri.getHost();
        return host != null && (host.equalsIgnoreCase(SITE_HOST) || host.toLowerCase().endsWith("." + SITE_HOST));
    }

    private void openOutside(Uri uri) {
        if (uri == null || uri.getScheme() == null) {
            return;
        }
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, uri));
        } catch (Exception ignored) {
            // No browser for this link: leave the player on the site.
        }
    }

    @Override
    public void onBackPressed() {
        if (webView != null && webView.canGoBack()) {
            webView.goBack();
            return;
        }
        cancel();
    }

    @Override
    protected void onPause() {
        super.onPause();
        CookieManager.getInstance().flush();
    }

    @Override
    protected void onDestroy() {
        if (webView != null) {
            webView.stopLoading();
            webView.setWebViewClient(null);
            webView.setWebChromeClient(null);
            webView.destroy();
            webView = null;
        }
        super.onDestroy();
    }
}
