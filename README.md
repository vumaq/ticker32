# ticker32

[![Watch the video](https://img.youtube.com/vi/z-gs7RroK8A/hqdefault.jpg)](https://www.youtube.com/watch?v=z-gs7RroK8A)

A coin's price on the [Waveshare ESP32-S3-Touch-AMOLED-1.8](https://www.waveshare.com/esp32-s3-touch-amoled-1.8.htm),
from [CoinGecko](https://www.coingecko.com): the price, how it's moved over the last hour, day or week with a chart,
and what your holding is worth. A remake of the original ticker32 on
[uiFramework32](https://github.com/vumaq/uiFramework32), like weather32 and valveDisplay32.

## Using it

- **Hold the screen for 3 seconds**: it opens its own Wi-Fi network, `ticker32`, and shows its password. Join it and
  open http://192.168.4.1: that page only sets the home Wi-Fi. A tap closes it.
- **On the home network**, http://ticker32.local (or its address) is its home page: the price, the chart and every
  pair's price. Add it to a phone's home screen to keep it. **Admin** there has every setting: the pairs (from
  Binance, OKX, MEXC, Gate or CoinGecko) and how many you hold, the chart (candle length, how many, line, shaded or
  candles, a moving average), how often prices come, the brightness (dimmer at night, and going dark when it's left alone), the clock, Wi-Fi, and
  firmware updates.

## The stand

### Parts and tools

![Parts and Tools Required](https://github.com/vumaq/ticker32/blob/main/docs/images/parts.jpg?raw=true)

- **WAVESHARE ESP32-S3 1.8″ AMOLED Touch Display Development Board**  
  Available from: waveshare.com/esp32-s3-touch-amoled-1.8.htm [waveshare.com/esp32-s3-touch-amoled-1.8.htm](https://www.waveshare.com/esp32-s3-touch-amoled-1.8.htm?&aff_id=114863)
- **Ticker32 3D printed power stand** (PETG)  
  The STL 3D print file is available free from: [https://www.printables.com/model/1355637-waveshare-esp32-s3-18inch-amoled-touch-display-3d](https://www.printables.com/model/1355637-waveshare-esp32-s3-18inch-amoled-touch-display-3d)
- **NOTOW Elbow USB-A to USB-C 90° braided cable**  
  Available from AliExpress: [aliexpress.com/w/wholesale--notow-elbow-usb-to-type-c-90-degrees-braid.html](https://aliexpress.com/w/wholesale--notow-elbow-usb-to-type-c-90-degrees-braid.html)
- **Teaspoon or dessert spoon** with a handle that fits sideways into the cavity in the base.
- **Tube of CA glue** (optional)

### Assembly

| ![Fig 1](https://github.com/vumaq/ticker32/blob/main/docs/images/fig1.jpg?raw=true)<br>**Fig 1** | ![Fig 2](https://github.com/vumaq/ticker32/blob/main/docs/images/fig2.jpg?raw=true)<br>**Fig 2** | ![Fig 3](https://github.com/vumaq/ticker32/blob/main/docs/images/fig3.jpg?raw=true)<br>**Fig 3** |
|:---:|:---:|:---:|
| ![Fig 4](https://github.com/vumaq/ticker32/blob/main/docs/images/fig4.jpg?raw=true)<br>**Fig 4** | ![Fig 5](https://github.com/vumaq/ticker32/blob/main/docs/images/fig5.jpg?raw=true)<br>**Fig 5** | ![Fig 6](https://github.com/vumaq/ticker32/blob/main/docs/images/fig6.jpg?raw=true)<br>**Fig 6** |


1. Turn the power stand upside down and observe the cable cavities (see Fig 1).  
2. Insert the USB-C (90°) end of the cable into the cavity in the base, with the metal connector protruding through the passthrough (see Fig 2).  
3. Using the spoon handle, gently press the USB-C plug forward and down into place (see Fig 3).  
4. Align the protruding metal part of the USB-C plug with the oblong hole on the inside of the power stand and adjust if necessary (see Fig 5).  
5. Press firmly on the back of the USB-C plug until it locks into place (see Fig 4).  
6. Ensure the plastic surrounding the metal connector is nearly flush with the bottom surface of the display guide (see Fig 5).  
7. Gently press the braided cable into the slot provided; the slot is designed to retain the cable without adhesives.  
8. Slide the Waveshare 1.8″ AMOLED display into the power stand using the rear guides; the USB-C plug should insert 3–4 mm without resistance, clicking into place when fully inserted (see Fig 6).

**Check your work!** Gently slide the WAVESHARE 1.8” OLED Display into the power stand using the rear guides, the USB-C plug should slide into the display about 3 to 4mm without any resistance, if not check your work, if correct the display will click into place when pressed down fully, see fig 6.

> **Note:** If the display fits correctly, you may optionally apply a small drop of CA glue to the back of the USB-C plug for extra security.

### Disclaimer
This 3D USB-C power stand design, including the associated STL file(s), is provided free of charge by our software development group **for informational and prototyping purposes only.**

- The **software team does not supply** any physical components, including the 3D-printed parts, USB-C cables, or other hardware.  
- Assembly and use of this USB-C power stand is performed **at your own risk.**  
- We make **no guarantees** regarding fit, function, durability, electrical safety, or compatibility with your specific hardware setup.  
- Always follow appropriate **electrical safety** and **mechanical stability** precautions when assembling or using custom hardware.  
- The provided STL files and associated design are for **personal and non-commercial use only**, unless otherwise stated.  
- By downloading or using the provided design files, you acknowledge that you are solely responsible for the correct and safe use of the components involved.

By downloading or using the provided design files, you acknowledge that you are solely responsible for the correct and safe use of the components involved.

### Contact

Have questions, found a bug, or want to suggest a feature? Feel free to drop me a line at **hello@ticker32.com**.

### Support this project

☕ Found this project useful? [Buy me a coffee on Ko-fi](https://ko-fi.com/vumaq) to support future updates!

The original firmware (v0.0.1, set up from a microSD card) is still in `releases/`, with its `tools/flash.py`.

## Building

```sh
git clone --recurse-submodules ...
arduino-cli core install esp32:esp32@4.0.0          # the versions it's built and tested with
arduino-cli lib install ArduinoJson@7.4.3 "GFX Library for Arduino@1.7.0"
python3 tools/make_assets.py   # ticker32/fonts.h: the price's digits (needs Pillow, fonts-inter)
python3 tools/make_page.py     # ticker32/page.h: the pages and app icons (needs rsvg-convert; see uiFramework32/tools/uipage.py)
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB \
  --library uiFramework32 ticker32
```

Releases: set the version in `ticker32/version.h`, commit, run `tools/release.sh`.

## Serial (USB, 115200)

| | |
|---|---|
| `?` | Status |
| `S` | Send a screenshot (`uiFramework32/tools/screenshot.py out.png`) |
| `T<x>,<y>[,ms]` | A finger there for 150 ms (or that long) |
| `A` | Open the setup network |
| `P` | A new setup network password |
| `J<network><tab><password>` | Save the Wi-Fi and restart |
| `X` | Forget every setting and restart |
| `V` / `U<url>` | Check GitHub for an update / install from that address |
| `Q` | Restart |
| `N` | Show the next one set up in Admin |
| `Y` / `I` | The next chart type / candle length, until it restarts |
| `D` | Made-up prices, to see the screen without the internet |

The letters from `?` to `Q` do the same on every 32 board (uiFramework32's README).

Prices from CoinGecko's free API: the price every minute, the chart every 5 minutes (the week's every 30).
Inter font: SIL Open Font License 1.1 (`assets/LICENSE-inter.txt`).
