// ticker32: crypto prices on the Waveshare ESP32-S3-Touch-AMOLED-1.8, straight from an exchange (Binance, OKX, MEXC,
// Gate) or CoinGecko: a pair's price, its candles (1 minute to a week each) as a line, a shaded line or candles, how
// it's moved, and what your holding is worth. Set up from its settings page (web.h): hold the screen for 3 seconds for
// its own Wi-Fi network, or open http://ticker32.local on the home network.
//
// Core 1 draws the screen (loop) and runs the network task (Wi-Fi, the page, the prices); core 0 sends frames to the
// panel (uiFramework32's ui32_panel.h).
//
// The screen: a tap shows the next of the pairs set up on the page; a 3 s hold opens the setup network and shows how to
// join it, and a tap then closes it. The pairs and the candles are chosen on the page.
//
// Serial (USB, 115200):
//   ?             status
//   S             send a screenshot (uiFramework32/tools/screenshot.py)
//   T<x>,<y>[,ms] a finger there for 150 ms (or that long)
//   A             open the setup network
//   P             a new setup network password (the screen shows it)
//   N / I / Y     the next pair / candle length / way of drawing the chart
//   J<ssid>\t<pass>  join this Wi-Fi network (then restarts)
//   X             clear every setting (then restarts)
//   D             made-up candles, to see the screen without the internet (until the next real ones)
//   R             restart
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>
#include "HWCDC.h"
#include <ui32_panel.h>  // uiFramework32: the screen, its pins and the frame buffers
#include <ui32_hold.h>   // the 3 s hold that opens the settings
#include <ui32_touch.h>  // the touch screen
#include <ui32_chime.h>  // the chime when the hold opens the settings
#include "version.h"
HWCDC USBSerial;
#include "settings.h"
#include <ui32_fonts.h>  // the shared fonts
#include "fonts.h"       // and its own: the price's digits
#include "types.h"       // (its own file: Arduino writes prototypes above the sketch, before any type in it)

using ui32::W;
using ui32::H;
using ui32::fb;
using ui32::idx;
using ui32::mix;
using ui32::rgb;
using ui32::present;
using ui32::wantBrightness;

static const uint32_t SETUP_OPEN_MS = 30UL * 60 * 1000;  // the setup network closes by itself after this
static const uint32_t STALE_MS = 10 * 60000; // a price older than this says how old it is

// ---- colours: the settings page's ------------------------------------------------------------------------------
static const uint16_t C_PAGE = rgb(0x0a, 0x11, 0x1e), C_LINE = rgb(0x1f, 0x2c, 0x44), C_FG = rgb(0xe6, 0xed, 0xf7),
                      C_DIM = rgb(0x8f, 0xa1, 0xbb), C_FAINT = rgb(0x5a, 0x6a, 0x83), C_ACC = rgb(0x4f, 0x9d, 0xff),
                      C_UP = rgb(0x34, 0xd3, 0x99), C_DOWN = rgb(0xf8, 0x71, 0x71), C_WARN = rgb(0xfb, 0xbf, 0x24);

// ---- drawing ----------------------------------------------------------------------------------------------------
// everything is drawn through this (uiFramework32's text and shapes too)
inline void blend(int x, int y, uint16_t c, uint32_t a) {
  if ((unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H && a) {
    uint16_t *p = fb + idx(x, y);
    *p = a >= 255 ? c : mix(*p, c, a);
  }
}
#include <ui32_text.h>  // uiFramework32: text, and the setup network's screen
#include <ui32_draw.h>  // boxes, discs, rings and lines
#include <ui32_topbar.h>  // the top line: the day and time, the Wi-Fi bars
using namespace ui32::draw;
using ui32::Align;
using ui32::LEFT;
using ui32::CENTER;
using ui32::RIGHT;
using ui32::textWidth;
using ui32::drawText;
using ui32::fit;

// a triangle, anti-aliased
void fillTri(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
  if ((x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0) < 0) std::swap(x1, x2), std::swap(y1, y2);  // clockwise
  auto edge = [](float ax, float ay, float bx, float by, float x, float y) {  // signed distance, + inside
    float ux = bx - ax, uy = by - ay;
    return ((y - ay) * ux - (x - ax) * uy) / sqrtf(ux * ux + uy * uy);
  };
  for (int y = (int)min(y0, min(y1, y2)) - 1; y <= (int)max(y0, max(y1, y2)) + 1; y++)
    for (int x = (int)min(x0, min(x1, x2)) - 1; x <= (int)max(x0, max(x1, x2)) + 1; x++) {
      float px = x + 0.5f, py = y + 0.5f;
      float in = min(min(edge(x0, y0, x1, y1, px, py), edge(x1, y1, x2, y2, px, py)), edge(x2, y2, x0, y0, px, py));
      float cov = constrain(in + 0.5f, 0.0f, 1.0f);
      if (cov > 0) blend(x, y, c, (uint32_t)(255 * cov));
    }
}


// ---- prices, written for the screen ----------------------------------------------------------------------------
// n with commas between the thousands and `dec` decimals
String grouped(double n, int dec) {
  char b[40];
  snprintf(b, sizeof b, "%.*f", dec, fabs(n));
  String s = b;
  int dot = s.indexOf('.');
  if (dot < 0) dot = s.length();
  for (int i = dot - 3; i > 0; i -= 3) s = s.substring(0, i) + "," + s.substring(i);
  return (n < 0 ? "-" : "") + s;
}
// a price's decimals: 2 from 100 up, 4 from 1, else 5 significant digits (0.045365, 0.000012345)
int priceDecimals(double p) {
  if (p >= 100) return 2;
  if (p >= 1) return 4;
  if (p <= 0) return 2;
  return constrain(-(int)floor(log10(p)) + 4, 2, 10);
}
// a price in quote, with its sign before it (or its code after it: into code, if asked)
String priceText(double p, int dec, const char *quote, String *code = nullptr) {
  const char *sign = signOf(quote);
  String num = grouped(p, dec);
  if (sign[0]) return String(sign) + num;
  String up = quote;
  up.toUpperCase();
  if (code) *code = up;
  else num += " " + up;
  return num;
}
// how many you hold: up to 4 decimals, without the zeros at the end
String amountText(double n) {
  String s = grouped(n, n >= 1000 ? 0 : 4);
  if (s.indexOf('.') >= 0) {
    while (s.endsWith("0")) s.remove(s.length() - 1);
    if (s.endsWith(".")) s.remove(s.length() - 1);
  }
  return s;
}
// a length of time, for "in the last ...": 60 min, 5 hours, 30 days
String spanText(uint32_t secs) {
  char b[24];
  if (secs < 2 * 3600) snprintf(b, sizeof b, "%lu min", (unsigned long)(secs / 60));
  else if (secs < 3 * 86400) snprintf(b, sizeof b, secs % 3600 ? "%.1f hours" : "%.0f hours", secs / 3600.0);
  else snprintf(b, sizeof b, secs % 86400 ? "%.1f days" : "%.0f days", secs / 86400.0);
  return b;
}
// how long ago, short, for under the chart, in the unit the whole span is best told in (so they all match): 45m,
// 2.5h, 3d
String agoText(uint32_t secs, uint32_t span) {
  float v;
  const char *unit;
  if (span <= 2 * 3600) v = secs / 60.0f, unit = "m";
  else if (span <= 3 * 86400) v = secs / 3600.0f, unit = "h";
  else v = secs / 86400.0f, unit = "d";
  char b[16];
  if (fabsf(v - roundf(v)) < 0.05f || v >= 10) snprintf(b, sizeof b, "%d%s", (int)roundf(v), unit);
  else snprintf(b, sizeof b, "%.1f%s", v, unit);
  return b;
}

// ---- what the exchange says (from the network task) ----------------------------------------------------------------
Market market = {};
SemaphoreHandle_t marketLock;
volatile bool wifiUp = false, tzChanged = false;
volatile uint32_t showGen = 1;  // goes up when the pair or the candles shown change: the network task starts again
volatile int rssi = 0;
bool madeUp = false;  // serial D: made-up candles shown, Wi-Fi or not
uint32_t busyUntil = 0;
struct Tick { double price; float change; uint32_t at; };
Tick ticks[MAX_PAIRS] = {};  // each pair's last price (shown straight away when it comes round again)
uint32_t triedAt[MAX_PAIRS] = {};  // when each other pair's price was last asked for


// GET url, its JSON into doc (only what filter keeps): false if it couldn't (code: the HTTP status, or < 0)
bool httpsJson(const String &url, JsonDocument &doc, JsonDocument *filter, int &code) {
  NetworkClientSecure client;
  client.setInsecure();  // public prices; nothing private is sent
  client.setHandshakeTimeout(10);
  HTTPClient http;
  http.useHTTP10(true);  // (not chunked: the JSON is read straight from the connection)
  http.setConnectTimeout(8000);
  http.setTimeout(10000);
  if (!http.begin(client, url)) return code = -1, false;
  http.addHeader("Accept", "application/json");
  code = http.GET();
  bool ok = false;
  if (code == 200) {
    // the whole answer first, then read: reading it as it comes broke off partway through bigger ones (a chart of a
    // hundred candles and more), which then never loaded
    String body = http.getString();
    DeserializationError err = filter ? deserializeJson(doc, body, DeserializationOption::Filter(*filter))
                                      : deserializeJson(doc, body);
    ok = !err;
    if (err) USBSerial.printf("prices: bad JSON from %s (%s, %u bytes)\n", url.c_str(), err.c_str(), body.length());
  } else USBSerial.printf("prices: %d from %s\n", code, url.c_str());
  http.end();
  if (code == 429 || code == 418) busyUntil = millis() + 90000 | 1;  // too many requests: a minute and a half off
  return ok;
}

#include "sources.h"

// every entry's chart, kept (in PSRAM) so a tap shows the next one straight away; the one shown is fetched again
// then, and the others now and then in the background
Chart *charts = nullptr;
uint32_t chartTriedAt[MAX_PAIRS] = {};

bool chartIsFor(const Chart &c, const Pair &p, uint8_t iv, uint32_t span) {
  return c.at && c.key.source == p.source && !strcmp(c.key.base, p.base) && !strcmp(c.key.quote, p.quote) && c.iv == iv &&
         c.span == span;
}

// fetch entry i's chart (its candles, and before them the ones the moving average needs) into charts[i]
bool fetchChart(int i, const Pair &p, uint8_t iv, uint32_t span, char *err, size_t errLen) {
  static Candle got[MAX_CANDLES + MAX_MA];
  int want = candlesFor(iv, span), n = 0;
  if (!src::candles(p, iv, want + cfg.ma, got, n, err, errLen)) return false;
  if (!charts) return true;
  xSemaphoreTake(marketLock, portMAX_DELAY);  // (a tap reads them too)
  Chart &c = charts[i];
  int extra = max(0, n - want);
  c.nPre = 0;
  for (int k = max(0, extra - MAX_MA); k < extra; k++) c.pre[c.nPre++] = got[k].c;
  memcpy(c.c, got + extra, (n - extra) * sizeof(Candle)), c.n = n - extra;
  c.key = p, c.iv = iv, c.span = span, c.at = millis() | 1;
  xSemaphoreGive(marketLock);
  return true;
}

// the shown one's chart from charts[i] (with the market locked)
void chartToMarket(int i) {
  const Chart &c = charts[i];
  memcpy(market.candles, c.c, c.n * sizeof(Candle)), market.nCandles = c.n;
  memcpy(market.pre, c.pre, c.nPre * sizeof(float)), market.nPre = c.nPre;
}

void showChanged() { showGen++; }
void settingsChanged(bool pairsChanged) {
  tzChanged = true;
  if (pairsChanged) {
    memset(ticks, 0, sizeof ticks);
    memset(triedAt, 0, sizeof triedAt);
    showChanged();
  }
}

void priceJson(JsonDocument &d) {
  xSemaphoreTake(marketLock, portMAX_DELAY);
  const Pair &p = cfg.pairs[cfg.pair];
  d["pair"] = cfg.pair;
  d["interval"] = INTERVAL_NAME[cfg.interval];
  if (market.havePrice) {
    d["price"] = market.price;
    d["text"] = priceText(market.price, priceDecimals(market.price), p.quote);
    d["change24"] = market.change24;
    d["age"] = (millis() - market.fetchedAt) / 1000;
  }
  d["candles"] = market.nCandles;
  if (market.error[0]) d["error"] = market.error;
  JsonArray a = d["ticks"].to<JsonArray>();
  for (int i = 0; i < cfg.nPairs; i++) {
    JsonObject o = a.add<JsonObject>();
    if (ticks[i].at) {
      o["text"] = priceText(ticks[i].price, priceDecimals(ticks[i].price), cfg.pairs[i].quote);
      o["change24"] = ticks[i].change;
    }
  }
  xSemaphoreGive(marketLock);
}

// the chart for the home page: priceJson, and what the screen draws (the candles, the closes before them for the
// moving average, how it's drawn)
void chartJson(JsonDocument &d) {
  priceJson(d);
  xSemaphoreTake(marketLock, portMAX_DELAY);
  d["gen"] = market.gen;
  d["intervalSecs"] = INTERVAL_SECS[market.interval];
  d["want"] = cfg.candles;
  d["style"] = cfg.style;
  d["ma"] = cfg.ma;
  JsonArray k = d["candles"].to<JsonArray>();
  for (int i = 0; i < market.nCandles; i++) {
    const Candle &c = market.candles[i];
    JsonArray a = k.add<JsonArray>();
    a.add(c.t), a.add(c.o), a.add(c.h), a.add(c.l), a.add(c.c);
  }
  JsonArray pre = d["pre"].to<JsonArray>();
  for (int i = 0; i < market.nPre; i++) pre.add(market.pre[i]);
  xSemaphoreGive(marketLock);
}

ui32::BrightPreview brightPreview;  // the settings page open: the brightness being set shows (uiFramework32)
#include "web.h"

// the price came: kept, and the last candle follows it (a new one starts when its time is up)
void gotPrice(int pi, uint32_t gen, double price, float change) {
  xSemaphoreTake(marketLock, portMAX_DELAY);
  ticks[pi] = {price, change, millis() | 1};
  if (gen == showGen) {
    market.price = price;
    market.change24 = change;
    market.havePrice = true;
    market.fetchedAt = millis();
    if (market.nCandles) market.error[0] = 0;  // (no chart yet: why it didn't come stays shown)
    uint32_t now = time(nullptr), len = INTERVAL_SECS[market.interval];
    if (market.nCandles && now > 1700000000) {
      Candle &c = market.candles[market.nCandles - 1];
      if (now >= c.t + len) {  // its time is up: the next one
        if (market.nCandles == cfg.candles || market.nCandles == MAX_CANDLES) {
          if (market.nPre == MAX_MA) memmove(market.pre, market.pre + 1, --market.nPre * sizeof(float));
          if (cfg.ma) market.pre[market.nPre++] = market.candles[0].c;
          memmove(market.candles, market.candles + 1, --market.nCandles * sizeof(Candle));
        }
        market.candles[market.nCandles++] = {now / len * len, (float)price, (float)price, (float)price, (float)price};
      } else c.c = price, c.h = max(c.h, (float)price), c.l = min(c.l, (float)price);
    }
  }
  xSemaphoreGive(marketLock);
}

// ---- the network task: Wi-Fi, the setup network, the page, the prices ---------------------------------------------
void netTask(void *) {
  charts = (Chart *)ps_calloc(MAX_PAIRS, sizeof(Chart));  // (none: each chart is fetched when it's shown)
  WiFi.setHostname("ticker32");
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (cfg.ssid[0]) WiFi.begin(cfg.ssid, cfg.pass);
  web::begin();
  bool mdns = false, timeSet = false;
  uint32_t lastTry = millis(), seenGen = 0, lastTick = 0, lastCandles = 0, lastAsk = 0;
  for (;;) {
    web::poll();
    vTaskDelay(pdMS_TO_TICKS(web::net.apOn ? 5 : 20));
    uint32_t now = millis();
    bool up = WiFi.status() == WL_CONNECTED;
    if (up != wifiUp) {
      wifiUp = up;
      USBSerial.printf("wifi: %s\n", up ? WiFi.localIP().toString().c_str() : "disconnected");
      if (up && !mdns) mdns = MDNS.begin("ticker32"), MDNS.addService("http", "tcp", 80);
      if (up && !timeSet) {
        configTzTime(cfg.tz, "pool.ntp.org", "time.google.com");
        timeSet = true;
      }
    }
    if (tzChanged) {
      tzChanged = false;
      setenv("TZ", cfg.tz, 1);
      tzset();
    }
    static uint32_t tick = 0;
    if (now - tick >= 1000) {
      tick = now;
      if (up) rssi = WiFi.RSSI();
      // the setup network only opens when asked: a 3 s hold on the screen (or serial A). It closes with a tap on the
      // screen, or by itself after SETUP_OPEN_MS once no phone is on it
      if (web::wantAp) {
        web::wantAp = false;
        if (!web::net.apOn) web::net.startAp();
        web::net.pageOpened = false;  // (held again with it already on: the setup screen once more)
        web::apUntil = now + SETUP_OPEN_MS;
      }
      if (web::wantApOff) {
        web::wantApOff = false;
        if (web::net.apOn && web::net.joinState != 1) web::net.stopAp();
      }
      if (web::net.apOn && (long)(now - web::apUntil) >= 0 && web::net.joinState != 1 && WiFi.softAPgetStationNum() == 0)
        web::net.stopAp();
      if (!up && web::net.apOn && cfg.ssid[0] && web::net.joinState != 1 && now - lastTry > 120000) {
        lastTry = now;
        WiFi.begin(cfg.ssid, cfg.pass);
      }
    }
    // what's shown changed: start again with it (the pair's last price straight away, if there is one)
    uint32_t gen = showGen;
    int pi = cfg.pair;
    Pair p = cfg.pairs[pi];
    uint8_t iv = cfg.interval;
    if (gen != seenGen) {
      seenGen = gen;
      xSemaphoreTake(marketLock, portMAX_DELAY);
      market.pair = pi, market.interval = iv, market.gen = gen;
      market.havePrice = ticks[pi].at != 0;
      market.price = ticks[pi].price, market.change24 = ticks[pi].change, market.fetchedAt = ticks[pi].at;
      market.nCandles = market.nPre = 0;
      market.error[0] = 0;
      if (charts && chartIsFor(charts[pi], p, iv, cfg.viewSpan[pi])) chartToMarket(pi);  // kept: shown now, then fetched again
      xSemaphoreGive(marketLock);
      lastTick = lastCandles = 0;
      USBSerial.printf("prices: %s %s/%s, %d x %s\n", SOURCE_NAME[p.source], p.base, p.quote, cfg.candles,
                       INTERVAL_NAME[iv]);
    }
    if (!up || (busyUntil && (long)(now - busyUntil) < 0)) continue;
    busyUntil = 0;
    // one request at a time, spaced out (CoinGecko's free API allows only a few a minute)
    bool gecko = p.source == SRC_COINGECKO;
    if (lastAsk && now - lastAsk < (gecko ? 4000u : 1000u)) continue;
    uint32_t tickEvery = (gecko ? max<uint32_t>(cfg.refreshSecs, 60) : cfg.refreshSecs) * 1000UL;
    uint32_t candleEvery = constrain(INTERVAL_SECS[iv] / 2, gecko ? 300u : 15u, 1800u) * 1000UL;
    char err[72] = "";
    if (!lastCandles || now - lastCandles >= candleEvery) {
      lastAsk = now;
      bool ok = fetchChart(pi, p, iv, cfg.viewSpan[pi], err, sizeof err);
      lastCandles = ok ? now : now - candleEvery + 20000;  // (failed: again in 20 s)
      xSemaphoreTake(marketLock, portMAX_DELAY);
      if (gen == showGen) {
        if (ok && charts) chartToMarket(pi);
        else if (!ok && !market.nCandles) strlcpy(market.error, err, sizeof market.error);  // (a kept one stays up)
      }
      xSemaphoreGive(marketLock);
    } else if (!lastTick || now - lastTick >= tickEvery) {
      lastAsk = now;
      double price;
      float change;
      if (src::ticker(p, price, change, err, sizeof err)) {
        lastTick = now;
        gotPrice(pi, gen, price, change);
      } else {
        lastTick = now - tickEvery + min<uint32_t>(tickEvery, 20000);
        xSemaphoreTake(marketLock, portMAX_DELAY);
        if (gen == showGen) strlcpy(market.error, err, sizeof market.error);
        xSemaphoreGive(marketLock);
      }
    } else if (cfg.nPairs > 1) {  // nothing due: the other pairs' prices, oldest first (for the page, and a quick switch)
      int oldest = -1;
      uint32_t oldestAge = 0;
      for (int i = 0; i < cfg.nPairs; i++) {
        if (i == pi) continue;
        uint32_t last = max(ticks[i].at, triedAt[i]), age = last ? now - last : UINT32_MAX;
        uint32_t every = cfg.pairs[i].source == SRC_COINGECKO ? 180000 : 30000;
        if (age >= every && age >= oldestAge) oldest = i, oldestAge = age;
      }
      if (oldest >= 0 && !(cfg.pairs[oldest].source == SRC_COINGECKO && gecko)) {
        lastAsk = now;
        Pair o = cfg.pairs[oldest];
        double price;
        float change;
        triedAt[oldest] = millis() | 1;  // (if it fails: not again straight away)
        if (src::ticker(o, price, change, err, sizeof err)) gotPrice(oldest, 0, price, change);
      } else if (charts) {  // no price due: the other entries' charts, so a tap shows them at once (not CoinGecko's)
        int pick = -1;
        uint32_t pickAge = 0;
        for (int i = 0; i < cfg.nPairs; i++) {
          if (i == pi || cfg.pairs[i].source == SRC_COINGECKO) continue;
          uint32_t every = constrain(INTERVAL_SECS[cfg.viewIv[i]] * 500UL, 60000UL, 1800000UL);  // (half a candle)
          bool have = chartIsFor(charts[i], cfg.pairs[i], cfg.viewIv[i], cfg.viewSpan[i]);
          uint32_t last = max(have ? charts[i].at : 0, chartTriedAt[i]), age = last ? now - last : UINT32_MAX;
          if (age >= every && age >= pickAge) pick = i, pickAge = age;
        }
        if (pick >= 0) {
          lastAsk = now;
          chartTriedAt[pick] = millis() | 1;
          fetchChart(pick, cfg.pairs[pick], cfg.viewIv[pick], cfg.viewSpan[pick], err, sizeof err);
        }
      }
    }
  }
}

// ---- the screen ---------------------------------------------------------------------------------------------------
ui32::Hold setupHold;
uint32_t lastTouchAt = 0, lastRotate = 0;
float brightNow = 0;

bool setupShown() { return web::net.apOn && !web::net.pageOpened; }
uint16_t upColour(bool up) { return up != cfg.upRed ? C_UP : C_DOWN; }

// the clock, as the top line shows it ("" until the time is known)
String clockText() {
  time_t t = time(nullptr);
  if (t < 1700000000) return "";
  struct tm tm;
  localtime_r(&t, &tm);
  char b[24];
  ui32::clockText(b, sizeof b, tm, cfg.hour24);
  return b;
}

// the top line, as on the other boards (uiFramework32's): the day and time on the left, the Wi-Fi bars on the right
// the shared top line, with the coin, its candle length and the chart's span ("Bitcoin / 1m / 1h") by the Wi-Fi bars
// (shorter: what to show instead if it doesn't fit, such as "ETH / 15m / 4h")
void drawTop(const char *name = nullptr, const char *shorter = nullptr) {
  int x = ui32::drawTopBar(wifiUp ? ui32::barsFor(rssi) : ui32::NO_WIFI, C_FG, cfg.hour24);
  if (name && name[0]) {
    int right = ui32::topRightLeft() - 14, room = right - x - 20;  // left of the bars (and the battery, off USB)
    if (shorter && textWidth(fTop, name) > room) name = shorter;
    drawText(fTop, fit(fTop, name, room).c_str(), right, ui32::TOP_BASE, C_FG, RIGHT);
  }
}

// a message in the middle of the screen (while there's no price), with a line under it
void drawMessage(const Pair &p, const char *msg, const char *sub) {
  drawTop();
  drawText(fHead, fit(fHead, msg, W - 40).c_str(), W / 2, 190, C_FG, CENTER);
  if (sub) drawText(fSmall, fit(fSmall, sub, W - 40).c_str(), W / 2, 228, C_DIM, CENTER);
}

void drawChart(const Market &m, int top, int bottom, uint32_t ms) {
  const int left = 24, right = W - 24;
  int n = m.nCandles;
  const Pair &p = cfg.pairs[m.pair];
  if (n < 2) {
    drawText(fSmall, m.error[0] ? fit(fSmall, m.error, W - 48).c_str() : "Getting the chart...", W / 2,
             (top + bottom) / 2 + 8, m.error[0] ? C_WARN : C_FAINT, CENTER);
    return;
  }
  float lo = m.candles[0].l, hi = m.candles[0].h;
  for (int i = 0; i < n; i++) lo = min(lo, m.candles[i].l), hi = max(hi, m.candles[i].h);
  if (cfg.style != 2) {  // a line through the closes: the highs and lows don't matter
    lo = hi = m.candles[0].o;  // (and where it started: the dashed line stays on the chart)
    for (int i = 0; i < n; i++) lo = min(lo, m.candles[i].c), hi = max(hi, m.candles[i].c);
  }
  // the moving average at each candle, where there are enough closes before it (NAN where there aren't)
  static float ma[MAX_CANDLES];
  int maN = cfg.ma;
  for (int i = 0; i < n; i++) {
    ma[i] = NAN;
    if (!maN || m.nPre + i + 1 < maN) continue;
    double sum = 0;
    for (int j = i - maN + 1; j <= i; j++) sum += j >= 0 ? m.candles[j].c : m.pre[m.nPre + j];
    ma[i] = sum / maN;  // (the scale is the price's alone: where the average is beyond it, it's left out)
  }
  if (hi - lo < hi * 1e-6f) hi += hi * 1e-3f + 1e-9f, lo -= lo * 1e-3f;  // flat: a line through the middle
  float pad = (hi - lo) * 0.06f;
  lo -= pad, hi += pad;
  int slots = max(n, (int)cfg.candles);  // (fewer than asked for, so far: they start at the left)
  float slot = (float)(right - left) / slots;
  auto X = [&](int i) { return left + (i + 0.5f) * slot; };
  auto Y = [&](float v) { return bottom - (v - lo) / (hi - lo) * (bottom - top); };
  bool up = m.candles[n - 1].c >= m.candles[0].o;
  uint16_t col = upColour(up);

  // where it started: a faint white dashed line, over the shading and under the price line
  float y0 = Y(m.candles[0].o);
  auto startLine = [&] {
    for (int x = left; x < right; x += 9)
      for (int d = 0; d < 5 && x + d < right; d++) blend(x + d, (int)y0, C_FG, 130);
  };

  auto drawMa = [&] {  // the moving average: a thin, soft white line
    for (int i = 0; i + 1 < n; i++)
      if (!isnan(ma[i]) && !isnan(ma[i + 1]) && ma[i] >= lo && ma[i] <= hi && ma[i + 1] >= lo && ma[i + 1] <= hi)
        line(X(i), Y(ma[i]), X(i + 1), Y(ma[i + 1]), 1.6f, C_FG, 150);
  };

  if (cfg.style == 2) {  // candles: a body from open to close, a wick from low to high
    startLine();
    float bw = max(1.0f, slot * 0.66f);
    for (int i = 0; i < n; i++) {
      const Candle &c = m.candles[i];
      uint16_t cc = upColour(c.c >= c.o);
      float x = X(i), ya = Y(max(c.o, c.c)), yb = Y(min(c.o, c.c));
      fillRect((int)roundf(x - 0.5f), (int)Y(c.h), 1, max(1, (int)(Y(c.l) - Y(c.h))), cc);
      fillRect((int)roundf(x - bw / 2), (int)ya, max(1, (int)roundf(bw)), max(1, (int)roundf(yb - ya)), cc);
    }
    drawMa();
    return;
  }
  if (cfg.style == 1) {  // under the line: the colour fading away downwards (dithered: it would show as steps)
    static const int8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    int seg = 0;
    for (int x = (int)X(0); x <= (int)X(n - 1); x++) {
      while (seg < n - 2 && X(seg + 1) < x) seg++;
      float f = constrain((x - X(seg)) / slot, 0.0f, 1.0f);
      float y = Y(m.candles[seg].c + (m.candles[seg + 1].c - m.candles[seg].c) * f);
      // past the chart's floor, softening away to the bottom of the screen (under the times)
      const int end = H - 1;
      for (int yy = (int)y + 1; yy <= end; yy++) {
        float f = (yy - y) / (end - y + 1);
        int a = (int)(84 * (1 - f) * (1 - f * 0.4f)) + BAYER[x & 3][yy & 3] / 2 - 4;
        if (a > 0) blend(x, yy, col, a);
      }
    }
  }
  startLine();
  drawMa();
  for (int i = 0; i + 1 < n; i++) line(X(i), Y(m.candles[i].c), X(i + 1), Y(m.candles[i + 1].c), 3, col);
  // now: a dot, with a ring going out from it every 2 s
  float cx = X(n - 1), cy = Y(m.candles[n - 1].c), k = (ms % 2000) / 2000.0f;
  ring(cx, cy, 3.5f + 8 * k, 1.5f, col, (uint8_t)(110 * (1 - k)));
  disc(cx, cy, 3.5f, col);
}

// how long the chart covers, short: 1h, 24h, 3d, 90d, 1y
String spanShort(uint32_t secs) {
  char b[16];
  if (secs == 365 * 86400) return "1y";
  if (secs % 3600 == 0 && secs <= 86400) snprintf(b, sizeof b, "%luh", (unsigned long)(secs / 3600));
  else if (secs % 86400 == 0) snprintf(b, sizeof b, "%lud", (unsigned long)(secs / 86400));
  else if (secs < 6 * 3600) snprintf(b, sizeof b, "%lum", (unsigned long)(secs / 60));
  else snprintf(b, sizeof b, "%.1fh", secs / 3600.0);
  return b;
}

void drawPriceScreen(uint32_t ms) {
  static Market m;  // a copy, so the network task isn't kept waiting while it's drawn
  xSemaphoreTake(marketLock, portMAX_DELAY);
  m = market;
  xSemaphoreGive(marketLock);
  const Pair &p = cfg.pairs[m.pair < cfg.nPairs ? m.pair : 0];

  if (!cfg.ssid[0] && !madeUp) return drawMessage(p, "Hold the screen for 3 s", "to set up ticker32");
  if (!m.havePrice) {
    if (!wifiUp) return drawMessage(p, "Connecting to Wi-Fi...", cfg.ssid);
    String sub = m.error[0] ? String(m.error) : String("from ") + SOURCE_NAME[p.source];
    return drawMessage(p, ("Getting " + String(p.name) + "...").c_str(), sub.c_str());
  }
  {  // the coin, its candles, the chart's time (the coin's symbol if its name makes it too long)
    String view = String(" / ") + INTERVAL_NAME[m.interval] + " / " + spanShort(cfg.viewSpan[m.pair < cfg.nPairs ? m.pair : 0]);
    String sym = p.source == SRC_COINGECKO ? String(p.name) : String(p.base);
    drawTop((String(p.name) + view).c_str(), (sym + view).c_str());
  }

  // the price counts steadily to a new one over the time until the next (another pair: straight to its price)
  static double from = 0, to = 0;
  static uint32_t countFrom = 0;
  static uint8_t pairWas = 255;
  if (m.pair != pairWas || to == 0) pairWas = m.pair, from = to = m.price, countFrom = 0;
  else if (m.price != to) {
    float k = min(1.0f, (ms - countFrom) / (cfg.refreshSecs * 1000.0f));
    from += (to - from) * k;  // from where it had got to
    to = m.price, countFrom = ms;
  }
  float k = min(1.0f, (ms - countFrom) / (cfg.refreshSecs * 1000.0f));
  double shown = from + (to - from) * k;

  // the chart's end follows the price between fetches of the candles: a new candle once its time has come (until the
  // next fetch brings it), and the last one's close where the price has got to
  if (m.nCandles >= 2) {
    time_t now = time(nullptr);
    uint32_t len = INTERVAL_SECS[m.interval];
    Candle &last = m.candles[m.nCandles - 1];
    if (now > 1700000000 && (uint32_t)now >= last.t + len && (uint32_t)now < last.t + 2 * len) {
      Candle c = {last.t + len, last.c, last.c, last.c, last.c};
      if (m.nCandles == MAX_CANDLES || m.nCandles >= cfg.candles) {
        if (m.nPre == MAX_MA) memmove(m.pre, m.pre + 1, --m.nPre * sizeof(float));
        if (cfg.ma) m.pre[m.nPre++] = m.candles[0].c;
        memmove(m.candles, m.candles + 1, (m.nCandles - 1) * sizeof(Candle));
      } else m.nCandles++;
      m.candles[m.nCandles - 1] = c;
    }
    Candle &end = m.candles[m.nCandles - 1];
    end.c = shown, end.h = max(end.h, (float)shown), end.l = min(end.l, (float)shown);
  }

  // the price, big (smaller if it's too wide); placed for the new price, so it doesn't jiggle while it counts
  int dec = priceDecimals(m.price);
  String code, price = priceText(m.price, dec, p.quote, &code);
  int codeW = code.length() ? textWidth(fLead, code.c_str()) + 10 : 0;
  const AAFont &pf = textWidth(fPrice, price.c_str()) + codeW <= W - 40 ? fPrice : fPriceS;
  int pw = textWidth(pf, price.c_str()) + codeW, px = (W - pw) / 2;
  drawText(pf, priceText(shown, dec, p.quote).c_str(), px, 124, C_FG);
  if (codeW) drawText(fLead, code.c_str(), px + pw - codeW + 10, 124, C_DIM);

  // how it's moved over the chart (over a day until the chart comes): an arrow, the percent, and over how long
  float change = m.change24;
  String when = " in a day";
  if (m.nCandles >= 2 && m.candles[0].o > 0) {
    change = (shown - m.candles[0].o) / m.candles[0].o * 100;  // (counting with the price)
    when = " in " + spanText(m.candles[m.nCandles - 1].t + INTERVAL_SECS[m.interval] - m.candles[0].t);
  }
  bool up = change >= 0;
  uint16_t col = upColour(up);
  char pct[16];
  snprintf(pct, sizeof pct, "%.2f%%", fabsf(change));
  uint32_t age = millis() - m.fetchedAt;
  bool stale = age > STALE_MS;  // an old price says how old it is, in place of over how long
  if (stale) when = "  from " + String((unsigned long)(age / 60000)) + " min ago";
  int w = 18 + textWidth(fLead, pct) + textWidth(fSmall, when.c_str()), x = (W - w) / 2, base = 168;
  if (up) fillTri(x, base - 4, x + 14, base - 4, x + 7, base - 17, col);
  else fillTri(x, base - 17, x + 14, base - 17, x + 7, base - 4, col);
  x += 18;
  x += drawText(fLead, pct, x, base, col);
  drawText(fSmall, when.c_str(), x, base, stale ? C_WARN : C_DIM);

  // what the holding is worth
  int top = 198;
  if (p.holding > 0) {
    double v = p.holding * m.price;
    String a = amountText(p.holding) + " " + (p.source == SRC_COINGECKO ? String(p.name) : String(p.base)) + "  =  ";
    String vs = priceText(v, v >= 1 ? 2 : priceDecimals(v), p.quote);
    int aw = textWidth(fSmall, a.c_str()), vw = textWidth(fLead, vs.c_str()), hx = (W - aw - vw) / 2;
    drawText(fSmall, a.c_str(), hx, 202, C_DIM);
    drawText(fLead, vs.c_str(), hx + aw, 202, C_FG);
    top = 226;
  }
  drawChart(m, top, 306, ms);

  // how long ago, along the bottom
  if (m.nCandles >= 2) {
    uint32_t span = m.candles[m.nCandles - 1].t + INTERVAL_SECS[m.interval] - m.candles[0].t;
    for (int i = 0; i < 5; i++) {
      int lx = 24 + i * (W - 48) / 4;
      String t = i == 4 ? String("now") : "-" + agoText(span * (4 - i) / 4, span);
      drawText(fLabel, t.c_str(), lx, 338, C_FG, i == 0 ? LEFT : i == 4 ? RIGHT : CENTER);
    }
  }
}

void drawScreen(uint32_t ms) {
  clearTo(C_PAGE);
  if (setupShown()) {  // how to join the setup network
    ui32::drawSetupScreen(web::SSID, {C_DIM, C_ACC, C_FG, C_FAINT});
    return;
  }
  drawPriceScreen(ms);
}

// ---- the brightness: the day's, or the night's between those hours; dark when left alone (uiFramework32) -------
bool nightNow() { return ui32::nightNow(cfg.dimStart, cfg.dimEnd); }
int brightTarget() {
  // the settings page open: the brightness being set, so a change shows straight away (uiFramework32)
  if (web::net.apOn && web::net.pageOpened) return max(1, brightPreview.level(cfg.bright, cfg.nightBright) * 255 / 100);
  int full = (nightNow() && !setupShown() ? cfg.nightBright : cfg.bright) * 255 / 100;
  if (millis() - lastTouchAt < 10000) full = max(full, cfg.bright * 255 / 100);  // touched: the day's for a while
  if (setupHold.holding()) return max(1, setupHold.fade(full));  // on its way to the settings: fading as it goes
  if (setupShown()) return full;
  return ui32::sleepLevel(full, millis() - lastTouchAt, ui32::sleepNow(cfg.sleepMin));  // (0: dark)
}

// ---- what's shown: the next pair, the next candle length --------------------------------------------------------
void nextPair(int step) {
  if (cfg.nPairs < 2) return;
  cfg.pair = (cfg.pair + cfg.nPairs + step) % cfg.nPairs;
  syncView(cfg);  // its own candles
  showChanged();
  // on the screen straight away, from what's kept (the network task, perhaps busy fetching, catches up after)
  int pi = cfg.pair;
  xSemaphoreTake(marketLock, portMAX_DELAY);
  market.pair = pi, market.interval = cfg.interval, market.gen = showGen;
  market.havePrice = ticks[pi].at != 0;
  market.price = ticks[pi].price, market.change24 = ticks[pi].change, market.fetchedAt = ticks[pi].at;
  market.nCandles = market.nPre = 0;
  market.error[0] = 0;
  if (charts && chartIsFor(charts[pi], cfg.pairs[pi], cfg.interval, cfg.viewSpan[pi])) chartToMarket(pi);
  xSemaphoreGive(marketLock);
  lastRotate = millis();
}
// (serial I) the pair shown: the next candle length that suits its time (not saved)
void nextInterval() {
  uint8_t source = cfg.pairs[cfg.pair].source;
  for (int k = 1; k < N_INTERVALS; k++) {
    int i = (cfg.interval + k) % N_INTERVALS;
    if (viewFits(source, i, cfg.viewSpan[cfg.pair])) {
      cfg.viewIv[cfg.pair] = i;
      syncView(cfg);
      showChanged();
      return;
    }
  }
}

// ---- touch: a 3 s hold opens the settings (as on the other boards); a tap shows the next pair ----
void pollTouch() {
  static uint32_t lastPoll = 0;
  if (millis() - lastPoll < 20) return;
  lastPoll = millis();
  ui32::power::poll();  // (the same I2C as the touch screen: the battery, every few seconds)
  static bool wasDown = false, swallow = false;  // the touch that wakes it does nothing else
  int x, y;
  bool down = ui32::touchRead(x, y);
  if (down && !wasDown) {
    uint8_t sm = ui32::sleepNow(cfg.sleepMin);  // (plugged in or on battery)
    swallow = sm && !setupShown() && millis() - lastTouchAt >= sm * 30000UL;  // dimmed or dark: left alone
    if (swallow) USBSerial.println("touch: awake");
  }
  wasDown = down;
  if (down) lastTouchAt = millis();  // (brighter for a while, at night)
  ui32::Hold::Event ev = setupHold.update(down, !setupShown() && !swallow);
  if (swallow) return;
  if (ev == ui32::Hold::HELD) {
    web::wantAp = true;
    ui32::chime::play();
    USBSerial.println("touch: held 3 s, opening the setup network");
  } else if (ev == ui32::Hold::LET_GO && setupShown()) {  // the setup screen: a tap closes it
    web::wantApOff = true;
    USBSerial.println("touch: closing the setup network");
  } else if (ev == ui32::Hold::LET_GO && cfg.nPairs > 1) {  // a tap: the next pair set up on the page (kept)
    nextPair(1);
    saveSoon();
    USBSerial.printf("touch: tap, showing %s\n", cfg.pairs[cfg.pair].name);
  }
}

// ---- serial -------------------------------------------------------------------------------------------------------
void status() {
  const Pair &p = cfg.pairs[cfg.pair];
  xSemaphoreTake(marketLock, portMAX_DELAY);
  USBSerial.printf("ticker32 v" FW_VERSION ": %s %s/%s (%d of %d), %d x %s: price %.8g (%s), %d candles, %s\n",
                   SOURCE_NAME[p.source], p.base, p.quote, cfg.pair + 1, cfg.nPairs, cfg.candles,
                   INTERVAL_NAME[cfg.interval], market.havePrice ? market.price : 0.0, market.havePrice ? "ok" : "none",
                   market.nCandles, market.error[0] ? market.error : "no errors");
  xSemaphoreGive(marketLock);
  USBSerial.printf("wifi %s %ddBm, setup network %s, time %s, brightness %d\n",
                   wifiUp ? WiFi.localIP().toString().c_str() : "(down)", (int)rssi, web::net.apOn ? "on" : "off",
                   clockText().c_str(), (int)brightNow);
  USBSerial.printf("power %s, battery %s %d%%%s\n", !ui32::power::ok ? "chip missing" : ui32::power::usb ? "usb" : "battery",
                   ui32::power::battery ? "connected" : "none", ui32::power::percent, ui32::power::charging ? ", charging" : "");
}

void serialCommand(String c) {
  c.trim();
  if (!c.length()) return;
  char k = c[0];
  String a = c.substring(1);
  if (k == '?') status();
  else if (k == 'S') ui32::sendScreenshot(USBSerial);
  else if (k == 'T') {  // T<x>,<y>: a finger there for 150 ms (or T<x>,<y>,<ms>)
    int comma = a.indexOf(',');
    if (comma > 0) {
      ui32::simX = a.toInt(), ui32::simY = a.substring(comma + 1).toInt();
      int c2 = a.indexOf(',', comma + 1);
      ui32::simUntil = millis() + (c2 > 0 ? constrain(a.substring(c2 + 1).toInt(), 20, 10000) : 150);
    }
  } else if (k == 'A') web::wantAp = true;
  else if (k == 'P') {
    newApPass();
    web::net.restartAp();
    USBSerial.println("setup network: new password");
  } else if (k == 'N') nextPair(1);
  else if (k == 'Y') cfg.style = (cfg.style + 1) % 3;  // the next way of drawing the chart (not saved)
  else if (k == 'I') nextInterval();
  else if (k == 'J') {
    int tab = a.indexOf('\t');
    String s = tab < 0 ? a : a.substring(0, tab), p = tab < 0 ? "" : a.substring(tab + 1);
    strlcpy(cfg.ssid, s.c_str(), sizeof cfg.ssid);
    strlcpy(cfg.pass, p.c_str(), sizeof cfg.pass);
    store.putBytes("cfg", &cfg, sizeof cfg);
    USBSerial.printf("wifi: saved %s, restarting\n", cfg.ssid);
    delay(200);
    ESP.restart();
  } else if (k == 'X') {
    store.clear();
    USBSerial.println("settings cleared, restarting");
    delay(200);
    ESP.restart();
  } else if (k == 'D') {  // made-up candles wandering around 0.045
    xSemaphoreTake(marketLock, portMAX_DELAY);
    uint32_t len = INTERVAL_SECS[market.interval], now = time(nullptr) > 1700000000 ? time(nullptr) : 1796440000;
    int n = cfg.candles;
    float v = 0.0455f;
    for (int i = 0; i < n; i++) {
      float o = v;
      v += 0.00012f * sinf(i / 5.0f) + 0.00006f * sinf(i * 2.3f) + 0.00001f;
      market.candles[i] = {(now / len - (n - 1 - i)) * len, o, max(o, v) + 0.00004f, min(o, v) - 0.00004f, v};
    }
    market.nCandles = n;
    market.price = v;
    market.change24 = -3.2f;
    market.havePrice = true;
    market.fetchedAt = millis();
    market.error[0] = 0;
    xSemaphoreGive(marketLock);
    madeUp = true;  // (the price screen, even without Wi-Fi)
    USBSerial.println("made-up candles");
  } else if (k == 'V') updater::wantCheck = true;
  else if (k == 'U' && a.length()) {
    updater::testUrl = a;
    updater::wantInstall = true;
  } else if (k == 'Q') ESP.restart();
  else USBSerial.println("commands: ? status, S screenshot, T<x>,<y>[,ms] tap, A setup network, P new setup password, N next, Y chart type, I candle length, D made-up prices, J<ssid><tab><pass>, X reset, V check update, U<url> install, Q restart");
}

void pollSerial() {
  static String line;
  while (USBSerial.available()) {
    char ch = USBSerial.read();
    if (ch == '\n' || ch == '\r') {
      serialCommand(line);
      line = "";
    } else if (line.length() < 200) line += ch;
  }
}

// ---- start-up -----------------------------------------------------------------------------------------------------
bool i2cPresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void flashCheck() {
  if (updater::flashedOverUsb(store) && ui32::afterUsbFlash())
    USBSerial.println("setup network: flashed over USB, so a new password of its own");
}

void setup() {
  USBSerial.begin(115200);
  updater::bootCheck();
  loadSettings();
  flashCheck();
  setenv("TZ", cfg.tz, 1);
  tzset();
  Wire.begin(IIC_SDA, IIC_SCL);
  bool v2 = i2cPresent(TOUCH_CST820) && !i2cPresent(TOUCH_FT3168);
  ui32::touchAddr = v2 ? TOUCH_CST820 : TOUCH_FT3168;
  ui32::panelStart(v2, 0, USBSerial);  // dark until the first frame
  USBSerial.printf("ticker32 v" FW_VERSION ": board %s, touch %s\n", v2 ? "V2 (CO5300)" : "original (SH8601)",
                   i2cPresent(ui32::touchAddr) ? "ok" : "MISSING");
  USBSerial.printf("chime: %s\n", ui32::chime::begin() ? "ok" : "codec not found");
  marketLock = xSemaphoreCreateMutex();
  lastTouchAt = millis();
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 1);
  updater::begin();
}

void loop() {
  pollSerial();
  pollTouch();
  saveIfDue();
  updater::confirmWhenRunning();
  uint32_t ms = millis();
  static uint32_t lastFrame = 0;
  int target = brightTarget();
  float step = (ms - lastFrame) * 0.6f;  // (about 0.4 s from dark to full)
  if (brightNow < target) brightNow = min<float>(target, brightNow + step);
  else if (brightNow > target) brightNow = max<float>(target, brightNow - step);
  // about 25 frames a second for the ring going out from now; 4 on the setup screen, which doesn't move
  if (ms - lastFrame < (setupShown() && !setupHold.holding() ? 250u : 40u)) {
    delay(2);
    return;
  }
  lastFrame = ms;
  // the next pair, every so often, once it's been left alone for half a minute
  if (cfg.rotateSecs && cfg.nPairs > 1 && !setupShown() && ms - lastTouchAt > 30000 && ms - lastRotate >= cfg.rotateSecs * 1000UL)
    nextPair(1);
  drawScreen(ms);
  wantBrightness = (int)brightNow;
  present();
}
