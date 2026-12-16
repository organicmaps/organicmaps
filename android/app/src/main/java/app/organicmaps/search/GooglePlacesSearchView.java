package app.organicmaps.search;

import android.annotation.SuppressLint;
import android.content.Context;
import android.net.Uri;
import android.webkit.WebResourceRequest;
import android.webkit.JavascriptInterface;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import androidx.annotation.NonNull;
import org.json.JSONObject;

/** Displays Google's attributed Places UI Kit list without adding a billing-enabled Android SDK. */
final class GooglePlacesSearchView extends WebView
{
  interface Listener
  {
    void onPlaceSelected(double lat, double lon);
    void onSearchError();
  }

  @NonNull private final Listener mListener;
  private boolean mReady;
  private boolean mDisposed;
  private String mPendingQuery = "";

  @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
  GooglePlacesSearchView(@NonNull Context context, @NonNull String demoKey, @NonNull Listener listener)
  {
    super(context);
    mListener = listener;
    WebSettings settings = getSettings();
    settings.setJavaScriptEnabled(true);
    settings.setDomStorageEnabled(true);
    settings.setAllowFileAccess(false);
    settings.setAllowContentAccess(false);
    settings.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
    setWebViewClient(new WebViewClient() {
      @Override
      public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request)
      {
        return true;
      }

      @Override
      public boolean shouldOverrideUrlLoading(WebView view, String url)
      {
        return true;
      }
    });
    addJavascriptInterface(new Bridge(), "OrganicMapsBridge");
    // HTTPS base URL gives the JavaScript loader a secure origin and Referer.
    // The Demo Key must be configured for this referrer in Google's console.
    String html = "<!doctype html><meta name='viewport' content='width=device-width,initial-scale=1'>"
        + "<style>body{margin:0;font:16px sans-serif}#status{padding:16px}</style>"
        + "<div id='status'>Loading Google Places…</div>"
        + "<gmp-place-search selectable><gmp-place-all-content></gmp-place-all-content>"
        + "<gmp-place-text-search-request></gmp-place-text-search-request></gmp-place-search>"
        + "<script>let request,revision=0,submittedQuery=''; function setQuery(q){"
        + "const current=++revision;submittedQuery='';if(!request)return;request.textQuery=null;"
        + "setTimeout(()=>{if(current!==revision)return;if(q){submittedQuery=q;request.textQuery=q}},0)}"
        + "function showError(){const status=document.getElementById('status');status.hidden=false;status.textContent='Google search unavailable';OrganicMapsBridge.onError()}"
        + "window.gm_authFailure=showError;"
        + "async function initPlaces(){try{await google.maps.importLibrary('places');"
        + "request=document.querySelector('gmp-place-text-search-request');"
        + "const list=document.querySelector('gmp-place-search');"
        + "list.addEventListener('gmp-load',()=>{document.getElementById('status').hidden=true});"
        + "list.addEventListener('gmp-error',showError);"
        + "list.addEventListener('gmp-select',e=>{const p=e.place;if(p&&p.location&&submittedQuery)"
        + "OrganicMapsBridge.onSelected(p.location.lat(),p.location.lng(),submittedQuery)});"
        + "OrganicMapsBridge.onReady()"
        + "}catch(e){showError()}}"
        + "</script><script async src='https://maps.googleapis.com/maps/api/js?key="
        + Uri.encode(demoKey) + "&v=weekly&loading=async&callback=initPlaces' onerror='showError()'></script>";
    loadDataWithBaseURL("https://appassets.androidplatform.net/", html, "text/html", "UTF-8", null);
  }

  void search(@NonNull String query)
  {
    if (mDisposed)
      return;
    mPendingQuery = query;
    if (mReady)
      evaluateJavascript("setQuery(" + JSONObject.quote(query) + ")", null);
  }

  void dispose()
  {
    mDisposed = true;
    removeJavascriptInterface("OrganicMapsBridge");
    destroy();
  }

  private final class Bridge
  {
    @JavascriptInterface
    public void onReady()
    {
      post(() -> {
        if (mDisposed)
          return;
        mReady = true;
        search(mPendingQuery);
      });
    }

    @JavascriptInterface
    public void onSelected(double lat, double lon, String query)
    {
      post(() -> {
        if (mDisposed)
          return;
        if (query != null && query.equals(mPendingQuery) && Double.isFinite(lat) && Double.isFinite(lon)
            && Math.abs(lat) <= 90 && Math.abs(lon) <= 180)
          mListener.onPlaceSelected(lat, lon);
      });
    }

    @JavascriptInterface
    public void onError()
    {
      post(() -> {
        if (!mDisposed)
          mListener.onSearchError();
      });
    }
  }
}
