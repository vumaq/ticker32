// Settings, kept on the board (NVS flash) and changed from its settings page (web.h).
// The Wi-Fi password is kept but never sent back out: to change it, enter it again.
#pragma once
#include <ui32_screen.h>  // (the sleep choices)
#include <Preferences.h>

// where a pair's prices come from
enum Source : uint8_t { SRC_COINGECKO, SRC_BINANCE, SRC_OKX, SRC_MEXC, SRC_GATE, N_SOURCES };
static const char *SOURCE_NAME[N_SOURCES] = {"CoinGecko", "Binance", "OKX", "MEXC", "Gate"};

// the candles: how long each one is
enum Interval : uint8_t { I_1M, I_5M, I_15M, I_30M, I_1H, I_4H, I_1D, I_1W, N_INTERVALS };
static const char *INTERVAL_NAME[N_INTERVALS] = {"1m", "5m", "15m", "30m", "1h", "4h", "1d", "1w"};
static const uint32_t INTERVAL_SECS[N_INTERVALS] = {60, 300, 900, 1800, 3600, 14400, 86400, 604800};

struct Pair {
  uint8_t source;   // Source
  char base[16];    // what's priced: PI, BTC (on CoinGecko: its id, pi-network)
  char quote[12];   // what it's priced in: USDT, USD, BTC
  char name[32];    // shown on the screen: Pi Network
  double holding;   // how many you hold (0: none): the screen shows what they're worth
};

static const int MAX_PAIRS = 8;

struct Settings {
  uint16_t version;
  // Wi-Fi
  char ssid[33];
  char pass[65];
  // the pairs, and the one shown
  Pair pairs[MAX_PAIRS];
  uint8_t nPairs, pair;
  // the chart: (intervals: no longer used) the candle length and how many candles of the pair shown (from its
  // viewIv and viewSpan, below), and as a line (0), a line with the colour under it (1) or candles (2)
  uint8_t intervals, interval, candles, style;
  bool upRed;        // up is red and down green (as in China and Japan)
  bool showHighLow;  // (not used: kept so saved settings still line up)
  // how often the price is asked for (seconds; CoinGecko's at most once a minute), and the next pair after this
  // many seconds untouched (0: stays)
  uint8_t refreshSecs;
  uint16_t rotateSecs;
  // where you are, for the clock (POSIX TZ rules, from uiFramework32's ui32_zones.h)
  char place[64];
  char tzName[48];
  char tz[64];
  bool hour24;
  // the screen: brightness (percent), and dimmer between dimStart and dimEnd (hours; the same hour: never)
  uint8_t bright, nightBright, dimStart, dimEnd;
  // a moving average over the chart: of this many candles' closes (0: none)
  uint8_t ma;
  // each pair's chart: its candle length (Interval) and the time it covers (seconds, one of SPAN_CHOICES)
  uint8_t viewIv[MAX_PAIRS];
  uint32_t viewSpan[MAX_PAIRS];
  uint8_t sleepMin;  // minutes untouched before the screen goes dark (dimming halfway there); 0: never
  // (new fields go here, at the end: a shorter saved copy from before still loads, the rest from defaults())
};

static const uint16_t SETTINGS_VERSION = 2;
static const uint8_t REFRESH_CHOICES[] = {5, 10, 30, 60};
static const uint16_t ROTATE_CHOICES[] = {0, 10, 30, 60, 300};
static const uint8_t MA_CHOICES[] = {0, 7, 20, 50};
static const uint32_t SPAN_CHOICES[] = {3600, 4 * 3600, 12 * 3600, 86400, 3 * 86400, 7 * 86400, 30 * 86400, 90 * 86400,
                                        365 * 86400};
static const int MIN_CANDLES = 6, MAX_CANDLES = 240;  // a chart's fewest and most candles (4 hours of 1 minute ones)

Settings defaults() {
  Settings s;
  memset(&s, 0, sizeof s);
  s.version = SETTINGS_VERSION;
  s.pairs[0] = {SRC_OKX, "PI", "USDT", "Pi Network", 0};
  s.pairs[1] = {SRC_BINANCE, "BTC", "USDT", "Bitcoin", 0};
  s.nPairs = 2;
  s.intervals = 1 << I_1M | 1 << I_5M | 1 << I_15M | 1 << I_1H | 1 << I_4H | 1 << I_1D;
  s.interval = I_1M;
  s.candles = 60;
  s.style = 1;
  s.refreshSecs = 10;
  strlcpy(s.place, "Christchurch, Canterbury, New Zealand", sizeof s.place);
  strlcpy(s.tzName, "Pacific/Auckland", sizeof s.tzName);
  strlcpy(s.tz, "NZST-12NZDT,M9.5.0,M4.1.0/3", sizeof s.tz);
  s.bright = 80;
  s.nightBright = 15;
  s.dimStart = 22;
  s.dimEnd = 7;
  return s;
}

Settings cfg;
Preferences store;

// the setup network's password: uiFramework32's, made up by the board (which the screen shows) or typed on the page
// (never shown)
#include <ui32_appass.h>
using ui32::apPass;
using ui32::apPassMade;
using ui32::newApPass;

// how a price in this is written: a sign before the number ("" : the code after it)
const char *signOf(const char *quote) {
  static const char *SIGNS[][2] = {{"USD", "$"}, {"USDT", "$"}, {"USDC", "$"}, {"FDUSD", "$"}, {"EUR", "€"},
                                   {"GBP", "£"}, {"JPY", "¥"},  {"CNY", "¥"},  {"AUD", "A$"},  {"NZD", "NZ$"},
                                   {"CAD", "C$"}, {"HKD", "HK$"}, {"SGD", "S$"}, {"BRL", "R$"}};
  for (auto &s : SIGNS)
    if (!strcasecmp(s[0], quote)) return s[1];
  return "";
}

// a symbol or CoinGecko id: letters, digits and dashes
bool validSymbol(const char *s, size_t cap) {
  if (!*s || strlen(s) >= cap) return false;
  for (; *s; s++)
    if (!isalnum((uint8_t)*s) && *s != '-') return false;
  return true;
}

// a pair made right: CoinGecko's id and currency in lowercase, an exchange's symbols in capitals
bool tidyPair(Pair &p) {
  p.base[sizeof p.base - 1] = p.quote[sizeof p.quote - 1] = p.name[sizeof p.name - 1] = 0;
  if (p.source >= N_SOURCES || !validSymbol(p.base, sizeof p.base) || !validSymbol(p.quote, sizeof p.quote)) return false;
  for (char *c = p.base; *c; c++) *c = p.source == SRC_COINGECKO ? tolower((uint8_t)*c) : toupper((uint8_t)*c);
  for (char *c = p.quote; *c; c++) *c = p.source == SRC_COINGECKO ? tolower((uint8_t)*c) : toupper((uint8_t)*c);
  if (!p.name[0]) strlcpy(p.name, p.base, sizeof p.name);
  if (!(p.holding >= 0 && p.holding < 1e15)) p.holding = 0;
  return true;
}

template <typename T, size_t N> bool oneOf(T v, const T (&list)[N]) {
  for (T c : list)
    if (v == c) return true;
  return false;
}

namespace src {
bool hasInterval(uint8_t source, uint8_t i);  // (sources.h)
}

// how many candles a chart has: its time over its candle length
int candlesFor(uint8_t iv, uint32_t span) { return span / INTERVAL_SECS[iv]; }
bool viewFits(uint8_t source, uint8_t iv, uint32_t span) {
  int n = candlesFor(iv, span);
  return src::hasInterval(source, iv) && oneOf(span, SPAN_CHOICES) && n >= MIN_CANDLES && n <= MAX_CANDLES;
}

// pair i's chart made right: a time from the list, and a candle length its source has that gives a sensible number of
// candles (the nearest to 60, keeping the time). From before charts were set for each pair: the one chart there was.
void tidyView(Settings &s, int i) {
  uint8_t source = s.pairs[i].source;
  if (!oneOf(s.viewSpan[i], SPAN_CHOICES)) {
    uint32_t want = s.viewSpan[i];
    if (!want) {
      uint8_t iv = s.interval < N_INTERVALS ? s.interval : (uint8_t)I_1M;
      s.viewIv[i] = iv;
      want = (s.candles ? s.candles : 60) * INTERVAL_SECS[iv];
    }
    uint32_t best = SPAN_CHOICES[0];
    for (uint32_t c : SPAN_CHOICES)
      if (fabsf(logf((float)c / want)) < fabsf(logf((float)best / want))) best = c;
    s.viewSpan[i] = best;
  }
  if (s.viewIv[i] < N_INTERVALS && viewFits(source, s.viewIv[i], s.viewSpan[i])) return;
  for (int pass = 0; pass < 2; pass++) {  // (none fits that time: 24 hours)
    int best = -1;
    for (int iv = 0; iv < N_INTERVALS; iv++)
      if (viewFits(source, iv, s.viewSpan[i]) &&
          (best < 0 || fabsf(logf(candlesFor(iv, s.viewSpan[i]) / 60.0f)) < fabsf(logf(candlesFor(best, s.viewSpan[i]) / 60.0f))))
        best = iv;
    if (best >= 0) {
      s.viewIv[i] = best;
      return;
    }
    s.viewSpan[i] = 86400;
  }
}

// the chart of the pair shown, where the rest of the firmware looks for it
void syncView(Settings &s) {
  s.interval = s.viewIv[s.pair];
  s.candles = candlesFor(s.interval, s.viewSpan[s.pair]);
}

void tidySettings(Settings &s) {  // every string ends, every number in range
  Settings d = defaults();
  s.ssid[sizeof s.ssid - 1] = s.pass[sizeof s.pass - 1] = 0;
  s.place[sizeof s.place - 1] = s.tzName[sizeof s.tzName - 1] = s.tz[sizeof s.tz - 1] = 0;
  int n = 0;
  for (int i = 0; i < min<int>(s.nPairs, MAX_PAIRS); i++)
    if (tidyPair(s.pairs[i])) s.pairs[n] = s.pairs[i], s.viewIv[n] = s.viewIv[i], s.viewSpan[n] = s.viewSpan[i], n++;
  if (!n) {
    memcpy(s.pairs, d.pairs, sizeof s.pairs), n = d.nPairs;
    memcpy(s.viewIv, d.viewIv, sizeof s.viewIv), memcpy(s.viewSpan, d.viewSpan, sizeof s.viewSpan);
  }
  s.nPairs = n;
  if (s.pair >= n) s.pair = 0;
  s.intervals = (1 << N_INTERVALS) - 1;  // (no longer used)
  for (int i = 0; i < n; i++) tidyView(s, i);
  syncView(s);
  if (!oneOf(s.ma, MA_CHOICES)) s.ma = d.ma;
  if (s.style > 2) s.style = d.style;
  if (!oneOf(s.refreshSecs, REFRESH_CHOICES)) s.refreshSecs = d.refreshSecs;
  if (!oneOf(s.rotateSecs, ROTATE_CHOICES)) s.rotateSecs = 0;
  s.bright = constrain(s.bright, 10, 100);
  s.nightBright = constrain(s.nightBright, 1, 100);
  s.dimStart %= 24, s.dimEnd %= 24;
  if (!ui32::validSleep(s.sleepMin)) s.sleepMin = 0;
}

// a board that ran weather32 or valveDisplay32 before: its Wi-Fi network carries over (copied on the board; their
// settings start the same way: a version, then the network's name and password)
void borrowWifi() {
  for (const char *ns : {"weather32", "valveDisplay32"}) {
    Preferences other;
    if (!other.begin(ns, true)) continue;
    size_t n = other.getBytesLength("cfg");
    static uint8_t buf[2048];
    const size_t need = offsetof(Settings, pass) + sizeof cfg.pass;
    if (n >= need && n <= sizeof buf && other.getBytes("cfg", buf, n) == n) {
      Settings s;
      memcpy(&s, buf, need);
      s.ssid[sizeof s.ssid - 1] = s.pass[sizeof s.pass - 1] = 0;
      if (s.ssid[0]) {
        memcpy(cfg.ssid, s.ssid, sizeof cfg.ssid);
        memcpy(cfg.pass, s.pass, sizeof cfg.pass);
        store.putBytes("cfg", &cfg, sizeof cfg);
        USBSerial.printf("wifi: using %s, saved by %s on this board\n", cfg.ssid, ns);
      }
    }
    other.end();
    if (cfg.ssid[0]) return;
  }
}

void loadSettings() {
  store.begin("ticker32");
  cfg = defaults();
  size_t n = store.getBytesLength("cfg");
  if (n >= offsetof(Settings, ssid) && n <= sizeof cfg) {
    Settings s = defaults();
    store.getBytes("cfg", &s, n);
    if (s.version == SETTINGS_VERSION) cfg = s;
    else if (s.version == 1) {  // (the first test build's: only its Wi-Fi carries over)
      memcpy(cfg.ssid, s.ssid, sizeof cfg.ssid);
      memcpy(cfg.pass, s.pass, sizeof cfg.pass);
    }
  }
  if (!cfg.ssid[0]) borrowWifi();
  tidySettings(cfg);
  ui32::loadApPass(store);  // a new board: a password of its own (the screen shows it)
  if (!apPassMade) newApPass();  // (one typed on the page before: the page no longer sets one, so the board's own)
}

// writing to flash stalls the screen for a moment, so changes are kept a moment after the last one
uint32_t saveAt = 0;
void saveSoon(uint32_t ms = 1500) { saveAt = millis() + ms | 1; }
void saveIfDue() {
  if (!saveAt || (long)(millis() - saveAt) < 0) return;
  saveAt = 0;
  Settings s;
  if (store.getBytes("cfg", &s, sizeof s) == sizeof s && !memcmp(&s, &cfg, sizeof s)) return;  // unchanged
  store.putBytes("cfg", &cfg, sizeof cfg);
}
