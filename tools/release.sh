#!/usr/bin/env bash
# Publish a release on vumaq/ticker32 (public), where boards look for updates: set the new version in
# ticker32/version.h, commit, then run this with the notes: tools/release.sh $'- one\n- two'. See uiFramework32/tools/release.sh.
cd "$(dirname "$0")/.."
NAME=ticker32 FQBN="esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB" \
  RELEASES=vumaq/ticker32 WHERE="its settings page, under Firmware" exec uiFramework32/tools/release.sh "$@"
