// What the exchange (or CoinGecko) says, kept by the network task and drawn by the screen (ticker32.ino)
#pragma once
#include <stdint.h>

struct Candle { uint32_t t; float o, h, l, c; };  // its start (Unix seconds), open, high, low, close
static const int MAX_MA = 50;  // the longest moving average

struct Market {
  uint8_t pair, interval;        // what this is for (cfg.pair, cfg.interval when it was asked)
  uint32_t gen;                  // which pair/interval change it belongs to
  bool havePrice;
  double price;
  float change24;                // percent, over the last 24 hours
  uint32_t fetchedAt;            // millis, when the price came
  Candle candles[MAX_CANDLES];   // oldest first
  int nCandles;
  float pre[MAX_MA];             // the closes before the first candle, oldest first: for the moving average
  int nPre;
  char error[72];                // what went wrong last ("" if nothing)
};

// an entry's chart, kept (ticker32.ino: charts)
struct Chart {
  uint32_t at;          // millis when it came (0: none)
  Pair key;             // what it's of: the pair, its candle length and time (the list can change under it)
  uint8_t iv;
  uint32_t span;
  int n, nPre;
  Candle c[MAX_CANDLES];
  float pre[MAX_MA];
};
