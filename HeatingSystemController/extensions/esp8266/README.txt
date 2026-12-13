NodeMCU v3 + PCA9685 extension (initial implementation)

Build from repository root:
  .venv/bin/pio run -d extensions/esp8266
Upload base configuration (LittleFS), then firmware, using your serial port:
  .venv/bin/pio run -d extensions/esp8266 -t uploadfs --upload-port PORT
  .venv/bin/pio run -d extensions/esp8266 -t upload --upload-port PORT
Do not use the master's SPIFFS image on this board.

Local configuration portal
--------------------------
Normally the ESP8266 joins the master network in STA mode only: its setup AP
and HTTP server are off. Connect D0/GPIO16 through a 10 kΩ pull-up to 3.3 V.
Jumper D0 to GND to enable the AP and HTTP server, and leave the jumper in
place while configuring. Remove it to turn off the AP and HTTP server without
disconnecting the master station link. GPIO16 is reserved for setup, not an
output or the auxiliary test LED; the test build still uses GPIO2 by default.

During setup the ESP8266 uses STA+AP. It cannot join two routers simultaneously,
and its AP shares the station channel. To use a router instead of the ESP32 AP,
put both devices on that router, set masterSSID/masterPassword for it, and set
masterAddress to the ESP32's station IPv4 address.

Connect to Heating-<six-digit chip ID in hex> with password HeatingSetup
(unless changed), then open http://192.168.50.1/ in a browser. The serial log
shows the exact SSID. This interface is only available through the setup AP,
not the station address. Avoid using 192.168.50.0/24 for the upstream network.
Change the setup AP password after provisioning. The configuration editor
shows non-secret settings; blank password/token inputs keep the saved values.
Save writes /config.json to LittleFS and restarts the slave; it does not
reformat LittleFS or overwrite /outputs.json. Missing or invalid settings leave
the station unprovisioned. Ground D0 as above to access the setup portal.

Factory reset: while the slave is running, hold the NodeMCU FLASH button
(D3/GPIO0 to GND) for at least 5 seconds and release it. Do not ground GPIO0
during power-up or reset: that enters the bootloader, not factory reset.
The reset restores the default AP password, hardware settings and an empty
master SSID/token. Re-enter the credentials and matching device ID before
reconnecting. Saved master-provisioned failsafe output data remains intact.

Slave diagnostics (USB serial, 115200 baud):
  .venv/bin/pio device monitor -d extensions/esp8266 --port PORT --baud 115200
Logs show boot, hardware and Wi-Fi status, rejected commands, saved output
configuration, and failsafe/recovery events. A status summary appears every
30 seconds; repeated UDP issues are rate-limited to one line per 5 seconds.
The timestamps are milliseconds since boot. Logs are not stored in flash;
leave the serial monitor running to capture what happened before a reset.

Edit data/config.json first. masterSSID/masterPassword must match the ESP32's
AP_SSID/AP_Password, not the router. masterAddress is the ESP32 AP address.
Match deviceId and token with the master's Extensions array. Use unique secrets.
GPIO numbers: SDA=4 (D2), SCL=5 (D1), OneWire=14 (D5), LED=12 (D6),
active buzzer=13 (D7). PCA9685 address defaults to 0x41, frequency 1000 Hz.
The master's config is in config/extensions.example.json (a fragment, not a
complete replacement configuration). GPIOs, address, frequency and inversion
are locally configured on the extension. One PCA9685 per extension in v1.

Mappings: ioOffset + physical channel = global IO. Each module reserves 16 IDs;
0..15 remain local. Up to 8 extension modules; offsets 16..65520, no overlap.
Pump IOnumber can be an explicit global IO (e.g. 106 for offset 100,
channel 6), or a legacy physical channel 0..15 when extension is present.
A safety-relay IO accepts either form on the SAME module. stopPumpIds are global IDs.
Sensor runtime keys are extension-name/DS18B20-ROM. PID has its own optional
extension field specifying its SENSOR source, independent of pump location.
Without extension, IDs/channels retain their existing local meaning.
The slave reports raw temperatures; existing Sensor offset handling remains.

Restart master after changing extension configuration. The master enables its
AP when extensions are configured, even if WifiMode was STA. Up to 8 stations
can join that AP; management clients count toward the same limit.

Protocol: UDP 42100 on the direct AP network, token + device ID, boot/failsafe
challenge, monotonic command sequence. Hello discovers the extension IP.
Master sends configuration and desired outputs periodically; slave validates
all outputs before applying and echoes sequence, temperatures and output commands.
These are command acknowledgements, NOT physical pump/flow feedback.
Token authentication relies on the WPA-protected network; not cryptographic
message signing. Use only a trusted AP and do not expose this port externally.
State API: global IO keys are desired commands; extension state has online and
ioN acknowledged commands. Missing/non-finite remote measurements stop PWM PID.
Extension unavailable is a red health condition. Invalid remote values are
omitted from /state instead of producing invalid JSON numbers.

At loss of valid commands (default 5 seconds) or Wi-Fi disconnect, the slave
applies per-channel failsafeValue, blinks the LED rapidly, and sounds the buzzer.
During normal operation the LED gives a short flash every two seconds. Saved failsafe
configuration is restored on reboot before network connection. First-ever boot
has no provisioned failsafe, so initializes all channels to zero. Provision and
test each board before connecting pumps. Configuration is persisted only when
it changes, not for each PWM command. Restored communication requires a fresh
challenge-matching command. Other configured modules keep being polled.

Not yet hardware verified. Bench-test master reboot, slave reboot, AP outage,
sensor removal, and output polarity before commissioning. ESP8266 firmware hang
or power loss cannot execute software failsafe; use hardware OE/watchdog where
that independent failure protection is required.

API sensor simulation (TESTINGOVER_API builds only)
------------------------------------------------
Build master: .venv/bin/pio run -e esp32wroom_testOverAPI
Build extension: .venv/bin/pio run -d extensions/esp8266 -e nodemcuv3_testOverAPI
Upload using the same environment name. Board ID nodemcuv2 remains the
PlatformIO hardware profile for the NodeMCU v3; nodemcuv3_testOverAPI is the
new test environment name.

Test extension skips PCA9685 initialization/writes and real DS18B20 reads.
No physical pump hardware is needed. The test firmware uses the board's
active-low LED instead of the external LED. Set testLedPin and testLedActiveLow
in the slave configuration if your board uses a different LED.
Test output configurations do not overwrite the saved production failsafe file.
Both devices still need base Wi-Fi/configuration and matching token/deviceId.

Once the test extension has connected and acknowledged its test capability:
  POST http://MASTER/extensions/test-sensors
  Content-Type: application/json
  {"extension":"Floor_and_Ceiling","sensors":{"2814576B00000059":45.5}}

Response 202 {"status":"queued","revision":1} means queued, not yet applied.
Master sends the snapshot in its periodic UDP commands and retries after loss.
GET /state on master: Floor_and_Ceiling.testOverApi="true" and
Floor_and_Ceiling.testRevision="1" confirm that version has been applied by the
extension. Also check online="true"; old acknowledgement alone is not freshness.
The usual Floor_and_Ceiling/2814576B00000059 sensor key then contains its value.
409 means the extension has not confirmed test capability (or is production).
404 means unknown extension; 400 means invalid or unconfigured sensor.

Each request REPLACES the entire simulated sensor snapshot for that module.
Omitted sensors and null values simulate unavailable measurements. An empty
sensors object clears all measurements. Values must be numeric, finite,
-55..125 C. IDs are physical 16-character uppercase hex ROMs, without prefix.
Maximum 32 entries. Test values are kept in RAM, not written to flash.
Normal firmware has neither this master endpoint nor the slave test endpoint.

Direct slave endpoint (optional; HTTP is available only while D0 is grounded):
  POST http://EXTENSION/setTemp
  Content-Type: application/json
  X-Extension-Token: SAME_TOKEN_AS_BASE_CONFIG
  {"sensors":{"2814576B00000059":45.5}}
A 200 response means locally applied. Once master simulation is queued, its
periodic snapshot overrides direct slave edits. Prefer the master endpoint.
