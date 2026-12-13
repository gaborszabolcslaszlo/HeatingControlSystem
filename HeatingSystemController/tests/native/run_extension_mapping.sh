#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p .pio/build/extension-tests
g++ -std=c++11 -Wall -Wextra -I src -I .pio/libdeps/esp32wroom/ArduinoJson/src \
  tests/native/extension_mapping.cpp -o .pio/build/extension-tests/mapping
.pio/build/extension-tests/mapping
g++ -std=c++11 -Wall -Wextra -I .pio/libdeps/esp32wroom/ArduinoJson/src \
  tests/native/extension_test_sensors.cpp -o .pio/build/extension-tests/test-sensors
.pio/build/extension-tests/test-sensors
