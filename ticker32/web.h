// The pages and their API. On the home network (http://ticker32.local or its address) the board serves its home page
// and the admin page; on its own Wi-Fi network "ticker32" (http://192.168.4.1, open while the screen's been held for
// 3 seconds) only a page for joining the home Wi-Fi. There every other address leads to it, so phones open it on
// joining.
//
//   GET  /                 the home page: the price, the chart and every pair's price (the setup network: Wi-Fi)
//   GET  /admin            every setting (the setup network: Wi-Fi)
//   GET  /manifest.webmanifest, /app-icon-192.png, /app-icon-512.png: for adding it to a phone's home screen
//   GET  /api/chart        /api/price, and the chart: the candles, the closes before them (for the moving average)
//   GET  /api/settings     everything but the Wi-Fi password (only whether one is saved)
//   POST /api/settings     change any of them (JSON); kept on the board
//   POST /api/check        {source, base, quote}: whether that pair is there, and its price (asks the exchange)
//   GET  /api/coins?q=     coins matching q (CoinGecko's search; needs the internet)
//   GET  /api/price        what the screen shows: the price, its change, when it was fetched, or what went wrong;
//                          and each pair's last price
//   GET  /api/scan, POST /api/wifi, GET /api/status, POST /api/appass: Wi-Fi and the setup network's password, and
//   GET  /api/places?q=    the town search, for the clock's time zone (uiFramework32's ui32_setup.h, ui32_places.h)
//   GET  /api/update       this version, and the latest release (checks GitHub when asked: ?check=1)
//   POST /api/update       install the latest release (then it restarts)
//   GET  /api/notes        what's new in the last 3 releases (fetched from GitHub by the board)
#pragma once
#include <WebServer.h>
#include "updater.h"
#include <ui32_setup.h>
#include <ui32_places.h>

// from ticker32.ino
void settingsChanged(bool pairsChanged);
void priceJson(JsonDocument &d);
void chartJson(JsonDocument &d);

namespace web {

static const char *SSID = "ticker32";  // the setup network
WebServer server(80);
ui32::Setup net;                  // the setup network, and joining the home Wi-Fi (uiFramework32)
volatile bool wantAp = false;     // a 3 s hold on the screen (or serial A): open the setup network
volatile bool wantApOff = false;  // a tap on the setup screen: close it
uint32_t apUntil = 0;             // ...until then (millis), and on after that while a phone is on it

#include "page.h"  // web/index.html, admin.html, setup.html and the app icons, built by tools/make_page.py

// the request came over the setup network (not the home one)
bool viaSetup() { return net.apOn && server.client().localIP() == WiFi.softAPIP(); }

void sendPage(const uint8_t *gz, size_t n) {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html", (const char *)gz, n);
}

// on the setup network every page is the Wi-Fi one
void page(const uint8_t *gz, size_t n) {
  if (viaSetup()) {
    net.pageServed();  // the setup screen gives way to the price
    sendPage(SETUP_GZ, sizeof SETUP_GZ);
  } else sendPage(gz, n);
}

void sendJson(int code, JsonDocument &doc) { ui32::sendJson(server, code, doc); }
bool readJson(JsonDocument &in) { return ui32::readJson(server, in); }

void pairJson(JsonObject o, const Pair &p) {
  o["source"] = p.source;
  o["base"] = p.base;
  o["quote"] = p.quote;
  o["name"] = p.name;
  o["holding"] = p.holding;
}

void handleSettingsGet() {
  JsonDocument d;
  d["ssid"] = cfg.ssid;
  d["passSaved"] = cfg.pass[0] != 0;  // never the password itself
  d["apPassSet"] = apPass[0] != 0;    // nor this one
  JsonArray pa = d["pairs"].to<JsonArray>();
  for (int i = 0; i < cfg.nPairs; i++) {
    JsonObject o = pa.add<JsonObject>();
    pairJson(o, cfg.pairs[i]);
    o["interval"] = cfg.viewIv[i];
    o["span"] = cfg.viewSpan[i];
  }
  JsonArray sp = d["spans"].to<JsonArray>();
  for (uint32_t c : SPAN_CHOICES) sp.add(c);
  d["intervalSecs"].to<JsonArray>();
  for (uint32_t c : INTERVAL_SECS) d["intervalSecs"].add(c);
  d["minCandles"] = MIN_CANDLES;
  d["maxCandles"] = MAX_CANDLES;
  d["maxPairs"] = MAX_PAIRS;
  d["pair"] = cfg.pair;
  d["ma"] = cfg.ma;
  d["style"] = cfg.style;
  d["upRed"] = cfg.upRed;
  d["refreshSecs"] = cfg.refreshSecs;
  d["rotateSecs"] = cfg.rotateSecs;
  d["place"] = cfg.place;
  d["tzName"] = cfg.tzName;
  d["hour24"] = cfg.hour24;
  d["sleepMin"] = cfg.sleepMin;
  d["plugSleepMin"] = ui32::pluggedSleep(cfg.sleepMin);
  d["bright"] = cfg.bright;
  d["nightBright"] = cfg.nightBright;
  d["dimStart"] = cfg.dimStart;
  d["dimEnd"] = cfg.dimEnd;
  // what there is to choose from: the sources, and which candle lengths each has
  JsonArray so = d["sources"].to<JsonArray>();
  for (int i = 0; i < N_SOURCES; i++) {
    JsonObject o = so.add<JsonObject>();
    o["name"] = SOURCE_NAME[i];
    int has = 0;
    for (int k = 0; k < N_INTERVALS; k++) has |= src::hasInterval(i, k) << k;
    o["intervals"] = has;
  }
  JsonArray iv = d["intervalNames"].to<JsonArray>();
  for (const char *n : INTERVAL_NAME) iv.add(n);
  sendJson(200, d);
}

bool readPair(JsonObjectConst o, Pair &p) {
  memset(&p, 0, sizeof p);
  p.source = o["source"] | 255;
  strlcpy(p.base, o["base"] | "", sizeof p.base);
  strlcpy(p.quote, o["quote"] | "", sizeof p.quote);
  strlcpy(p.name, o["name"] | "", sizeof p.name);
  p.holding = o["holding"] | 0.0;
  return tidyPair(p);
}

void handleSettingsPost() {
  JsonDocument in;
  if (!readJson(in)) return;
  Settings s = cfg;
  bool pairsChanged = false;
  if (in["pairs"].is<JsonArrayConst>()) {
    JsonArrayConst a = in["pairs"];
    if (!a.size() || a.size() > MAX_PAIRS) return server.send(400, "text/plain", "1 to 8 pairs");
    int n = 0;
    for (JsonObjectConst o : a) {
      if (!readPair(o, s.pairs[n])) return server.send(400, "text/plain", "a pair isn't right");
      s.viewIv[n] = o["interval"] | (int)I_1M;  // its chart (made to fit by tidySettings)
      s.viewSpan[n] = o["span"] | 3600;
      n++;
    }
    // the one shown stays shown, if it's still there: the same coin and chart (moved), or else the same coin in the
    // same place (its chart changed)
    const Pair &was = cfg.pairs[cfg.pair];
    auto sameCoin = [&](int i) {
      return s.pairs[i].source == was.source && !strcmp(s.pairs[i].base, was.base) && !strcmp(s.pairs[i].quote, was.quote);
    };
    s.pair = cfg.pair < n && sameCoin(cfg.pair) ? cfg.pair : 0;
    for (int i = 0; i < n; i++)
      if (sameCoin(i) && s.viewIv[i] == cfg.viewIv[cfg.pair] && s.viewSpan[i] == cfg.viewSpan[cfg.pair]) s.pair = i;
    s.nPairs = n;
  }
  if (in["pair"].is<int>()) s.pair = in["pair"];
  if (in["ma"].is<int>()) s.ma = in["ma"];
  if (in["style"].is<int>()) s.style = in["style"];
  if (in["upRed"].is<bool>()) s.upRed = in["upRed"];
  if (in["refreshSecs"].is<int>()) s.refreshSecs = in["refreshSecs"];
  if (in["rotateSecs"].is<int>()) s.rotateSecs = in["rotateSecs"];
  if (in["place"].is<const char *>()) strlcpy(s.place, in["place"], sizeof s.place);
  if (in["tzName"].is<const char *>()) {
    const char *rule = ui32::tzRule(in["tzName"]);
    if (!rule) return server.send(400, "text/plain", "a time zone the board doesn't know");
    strlcpy(s.tzName, in["tzName"], sizeof s.tzName);
    strlcpy(s.tz, rule, sizeof s.tz);
  }
  if (in["hour24"].is<bool>()) s.hour24 = in["hour24"];
  if (in["sleepMin"].is<int>() && ui32::validSleep(in["sleepMin"])) s.sleepMin = in["sleepMin"];
  if (in["plugSleepMin"].is<int>()) ui32::savePluggedSleep(in["plugSleepMin"]);
  if (in["bright"].is<int>()) s.bright = in["bright"];
  if (in["nightBright"].is<int>()) s.nightBright = in["nightBright"];
  if (in["dimStart"].is<int>()) s.dimStart = in["dimStart"];
  if (in["dimEnd"].is<int>()) s.dimEnd = in["dimEnd"];
  tidySettings(s);  // (and each pair's chart made to fit its source)
  pairsChanged = s.nPairs != cfg.nPairs || s.pair != cfg.pair || s.interval != cfg.interval || s.candles != cfg.candles ||
                 s.ma != cfg.ma;
  for (int i = 0; i < s.nPairs && !pairsChanged; i++)
    pairsChanged = s.pairs[i].source != cfg.pairs[i].source || strcmp(s.pairs[i].base, cfg.pairs[i].base) ||
                   strcmp(s.pairs[i].quote, cfg.pairs[i].quote) || s.viewIv[i] != cfg.viewIv[i] ||
                   s.viewSpan[i] != cfg.viewSpan[i];
  brightPreview.changed(cfg.bright, s.bright, cfg.nightBright, s.nightBright);  // (shown on the screen)
  cfg = s;
  saveSoon();
  settingsChanged(pairsChanged);
  server.send(200, "text/plain", "ok");
}

// is this pair there? Its price, from its source
void handleCheck() {
  JsonDocument in;
  if (!readJson(in)) return;
  Pair p;
  if (!readPair(in.as<JsonObjectConst>(), p)) return server.send(400, "text/plain", "letters and digits, like PI and USDT");
  if (WiFi.status() != WL_CONNECTED) return server.send(503, "text/plain", "no internet");
  double price;
  float change;
  char err[72];
  if (!src::ticker(p, price, change, err, sizeof err)) return server.send(404, "text/plain", err);
  JsonDocument d;
  pairJson(d.to<JsonObject>(), p);
  d["price"] = price;
  d["text"] = priceText(price, priceDecimals(price), p.quote);
  d["change24"] = change;
  sendJson(200, d);
}

// CoinGecko's search, cut down to what the page shows
void handleCoins() {
  if (WiFi.status() != WL_CONNECTED) return server.send(503, "text/plain", "no internet");
  String q = server.arg("q");
  q.trim();
  if (!q.length() || q.length() > 40) return server.send(400, "text/plain", "q");
  String enc;
  for (char c : q) {
    if (isalnum((uint8_t)c) || c == '-' || c == '.') enc += c;
    else {
      char b[4];
      snprintf(b, sizeof b, "%%%02X", (uint8_t)c);
      enc += b;
    }
  }
  JsonDocument filter, src;
  JsonObject f = filter["coins"].add<JsonObject>();
  f["id"] = f["name"] = f["symbol"] = f["market_cap_rank"] = true;
  int code;
  if (!httpsJson("https://api.coingecko.com/api/v3/search?query=" + enc, src, &filter, code))
    return server.send(502, "text/plain", code == 429 ? "CoinGecko is busy: try again in a minute" : "search failed");
  JsonDocument out;
  JsonArray a = out.to<JsonArray>();
  for (JsonObject c : src["coins"].as<JsonArray>()) {
    if (a.size() >= 10) break;
    JsonObject o = a.add<JsonObject>();
    o["id"] = c["id"];
    o["name"] = c["name"];
    o["symbol"] = c["symbol"];
    if (!c["market_cap_rank"].isNull()) o["rank"] = c["market_cap_rank"];
  }
  sendJson(200, out);
}

void begin() {
  server.on("/", HTTP_GET, [] { page(PAGE_GZ, sizeof PAGE_GZ); });
  server.on("/admin", HTTP_GET, [] { page(ADMIN_GZ, sizeof ADMIN_GZ); });
  // the home screen app: its manifest and icons
  server.on("/manifest.webmanifest", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "max-age=86400");
    server.send_P(200, "application/manifest+json", MANIFEST);
  });
  server.on("/app-icon-192.png", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "max-age=86400");
    server.send_P(200, "image/png", (const char *)APP_ICON_192, sizeof APP_ICON_192);
  });
  server.on("/app-icon-512.png", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "max-age=86400");
    server.send_P(200, "image/png", (const char *)APP_ICON_512, sizeof APP_ICON_512);
  });
  server.on("/api/chart", HTTP_GET, [] {
    JsonDocument d;
    chartJson(d);
    sendJson(200, d);
  });
  server.on("/api/settings", HTTP_GET, handleSettingsGet);
  server.on("/api/settings", HTTP_POST, handleSettingsPost);
  server.on("/api/check", HTTP_POST, handleCheck);
  server.on("/api/coins", HTTP_GET, handleCoins);
  server.on("/api/price", HTTP_GET, [] {
    JsonDocument d;
    priceJson(d);
    sendJson(200, d);
  });
  net.ssid = SSID;
  net.home(cfg.ssid, sizeof cfg.ssid, cfg.pass, sizeof cfg.pass, [] { saveSoon(200); });
  net.routes(server);         // Wi-Fi, the setup network's password, other addresses
  ui32::placesRoute(server);  // the town search
  updater::routes(server);    // /api/update and /api/notes
  server.begin();
}

// often, from the network task
void poll() {
  server.handleClient();
  net.poll();  // (and once a network set on the page has joined, a restart on it)
}

}  // namespace web
