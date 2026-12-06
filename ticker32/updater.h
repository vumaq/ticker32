// Firmware updates from the GitHub releases on vumaq/ticker32 (tools/release.sh makes them), and the
// settings page's routes for them: uiFramework32's ui32_updater.h, set up for this board.
#pragma once
#include "version.h"
#define UI32_NAME "ticker32"
#define UI32_REPO "vumaq/ticker32"
#define UI32_NVS "t32fw"
#define UI32_LOG USBSerial
#define UI32_CORE 1  // with the network task (core 0 is busy sending frames)
#include <ui32_updater.h>
