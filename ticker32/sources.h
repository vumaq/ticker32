// Asking the exchanges (and CoinGecko) for a pair's price and candles. Public market data: no keys, nothing private.
//
//   Binance  api.binance.com/api/v3          symbol PIUSDT     klines: [ms, open, high, low, close, ...]
//   OKX      www.okx.com/api/v5/market       instId PI-USDT    candles: {data: [[ms, o, h, l, c, ...]]}, newest first
//   MEXC     api.mexc.com/api/v3             symbol PIUSDT     klines as Binance's; its 24 h change is a fraction
//   Gate     api.gateio.ws/api/v4/spot       pair PI_USDT      candlesticks: [s, volume, close, high, low, open, ...]
//   CoinGecko api.coingecko.com/api/v3       id pi-network     no candles: market_chart's prices, made into candles
#pragma once
#include <ArduinoJson.h>

// in ticker32.ino
bool httpsJson(const String &url, JsonDocument &doc, JsonDocument *filter, int &code);

namespace src {

// each exchange's name for a candle length ("" : it has none)
static const char *BAR[N_SOURCES][N_INTERVALS] = {
    {"", "5m", "15m", "30m", "1h", "4h", "1d", "1w"},               // CoinGecko (made from its prices)
    {"1m", "5m", "15m", "30m", "1h", "4h", "1d", "1w"},             // Binance
    {"1m", "5m", "15m", "30m", "1H", "4H", "1Dutc", "1Wutc"},       // OKX
    {"1m", "5m", "15m", "30m", "60m", "4h", "1d", "1W"},            // MEXC
    {"1m", "5m", "15m", "30m", "1h", "4h", "1d", "7d"},             // Gate
};
bool hasInterval(uint8_t source, uint8_t i) { return source < N_SOURCES && i < N_INTERVALS && BAR[source][i][0]; }

String symbolOf(const Pair &p) {
  String b = p.base, q = p.quote;
  switch (p.source) {
    case SRC_OKX: return b + "-" + q;
    case SRC_GATE: return b + "_" + q;
    default: return b + q;
  }
}

float num(JsonVariantConst v) { return v.is<const char *>() ? atof(v.as<const char *>()) : v.as<float>(); }

// what went wrong, in words, from an HTTP status
void why(char *err, size_t n, const Pair &p, int code) {
  if (code == 429 || code == 418) snprintf(err, n, "%s is busy: trying again soon", SOURCE_NAME[p.source]);
  else if (code == 400 || code == 404) snprintf(err, n, "%s doesn't have %s/%s", SOURCE_NAME[p.source], p.base, p.quote);
  else if (code < 0) snprintf(err, n, "Couldn't reach %s", SOURCE_NAME[p.source]);
  else snprintf(err, n, "%s said %d", SOURCE_NAME[p.source], code);
}

// the price now, and its change over 24 hours (percent)
bool ticker(const Pair &p, double &price, float &change, char *err, size_t errLen) {
  String s = symbolOf(p), url;
  switch (p.source) {
    case SRC_COINGECKO:
      url = String("https://api.coingecko.com/api/v3/simple/price?include_24hr_change=true&ids=") + p.base +
            "&vs_currencies=" + p.quote;
      break;
    case SRC_BINANCE: url = "https://api.binance.com/api/v3/ticker/24hr?symbol=" + s; break;
    case SRC_OKX: url = "https://www.okx.com/api/v5/market/ticker?instId=" + s; break;
    case SRC_MEXC: url = "https://api.mexc.com/api/v3/ticker/24hr?symbol=" + s; break;
    case SRC_GATE: url = "https://api.gateio.ws/api/v4/spot/tickers?currency_pair=" + s; break;
  }
  JsonDocument d;
  int code;
  if (!httpsJson(url, d, nullptr, code)) return why(err, errLen, p, code), false;
  switch (p.source) {
    case SRC_COINGECKO: {
      JsonObject o = d[p.base];
      if (o.isNull() || o[p.quote].isNull()) return why(err, errLen, p, 404), false;
      price = o[p.quote].as<double>();
      change = o[String(p.quote) + "_24h_change"] | 0.0f;
      break;
    }
    case SRC_BINANCE:
    case SRC_MEXC:
      if (!d["lastPrice"].is<const char *>()) return why(err, errLen, p, 404), false;
      price = atof(d["lastPrice"]);
      change = num(d["priceChangePercent"]) * (p.source == SRC_MEXC ? 100 : 1);
      break;
    case SRC_OKX: {
      JsonObject o = d["data"][0];
      if (o.isNull()) return why(err, errLen, p, 404), false;
      price = atof(o["last"]);
      float open = num(o["open24h"]);
      change = open > 0 ? (price - open) / open * 100 : 0;
      break;
    }
    case SRC_GATE: {
      JsonObject o = d[0];
      if (o.isNull()) return why(err, errLen, p, 404), false;
      price = atof(o["last"]);
      change = num(o["change_percentage"]);
      break;
    }
  }
  return price > 0 || (why(err, errLen, p, 404), false);
}

// CoinGecko has no candles: its prices over enough days, put into candles of the length asked for
bool geckoCandles(const Pair &p, uint8_t iv, int n, Candle *out, int &got, char *err, size_t errLen) {
  uint32_t len = INTERVAL_SECS[iv], span = len * n;
  int days = constrain((int)((span + 86399) / 86400), 1, 365);
  String url = String("https://api.coingecko.com/api/v3/coins/") + p.base + "/market_chart?vs_currency=" + p.quote +
               "&days=" + days;
  JsonDocument filter, d;
  filter["prices"] = true;
  int code;
  if (!httpsJson(url, d, &filter, code)) return why(err, errLen, p, code), false;
  JsonArray a = d["prices"];
  if (!a.size()) return why(err, errLen, p, 404), false;
  uint32_t last = (uint32_t)((double)a[a.size() - 1][0] / 1000);
  uint32_t from = (last / len - (n - 1)) * len;  // the first candle's start
  got = 0;
  for (JsonArray pt : a) {
    uint32_t t = (uint32_t)((double)pt[0] / 1000);
    float v = pt[1].as<double>();
    if (t < from) continue;
    uint32_t start = t / len * len;
    if (!got || out[got - 1].t != start) {
      if (got >= n) break;
      out[got++] = {start, v, v, v, v};
    } else {
      Candle &c = out[got - 1];
      c.h = max(c.h, v), c.l = min(c.l, v), c.c = v;
    }
  }
  return got > 0;
}

// the last n candles of length iv, oldest first
bool candles(const Pair &p, uint8_t iv, int n, Candle *out, int &got, char *err, size_t errLen) {
  if (!hasInterval(p.source, iv)) return snprintf(err, errLen, "%s has no %s candles", SOURCE_NAME[p.source], INTERVAL_NAME[iv]), false;
  if (p.source == SRC_COINGECKO) return geckoCandles(p, iv, n, out, got, err, errLen);
  String s = symbolOf(p), bar = BAR[p.source][iv], url;
  switch (p.source) {
    case SRC_BINANCE: url = "https://api.binance.com/api/v3/klines?symbol=" + s + "&interval=" + bar + "&limit=" + n; break;
    case SRC_OKX: url = "https://www.okx.com/api/v5/market/candles?instId=" + s + "&bar=" + bar + "&limit=" + n; break;
    case SRC_MEXC: url = "https://api.mexc.com/api/v3/klines?symbol=" + s + "&interval=" + bar + "&limit=" + n; break;
    case SRC_GATE:
      url = "https://api.gateio.ws/api/v4/spot/candlesticks?currency_pair=" + s + "&interval=" + bar + "&limit=" + n;
      break;
  }
  JsonDocument d;
  int code;
  if (!httpsJson(url, d, nullptr, code)) return why(err, errLen, p, code), false;
  JsonArray a = p.source == SRC_OKX ? d["data"].as<JsonArray>() : d.as<JsonArray>();
  got = 0;
  for (JsonArray k : a) {
    if (got >= n) break;
    Candle c;
    if (p.source == SRC_GATE) c = {(uint32_t)atol(k[0]), num(k[5]), num(k[3]), num(k[4]), num(k[2])};
    else {
      uint64_t ms = k[0].is<const char *>() ? strtoull(k[0].as<const char *>(), nullptr, 10) : k[0].as<uint64_t>();
      c = {(uint32_t)(ms / 1000), num(k[1]), num(k[2]), num(k[3]), num(k[4])};
    }
    out[got++] = c;
  }
  if (p.source == SRC_OKX)  // newest first: turn it round
    for (int i = 0; i < got / 2; i++) std::swap(out[i], out[got - 1 - i]);
  if (!got) return why(err, errLen, p, 404), false;
  return true;
}

}  // namespace src
