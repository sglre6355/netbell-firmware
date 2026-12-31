# Build

- Use the ESP-IDF version that your esp-matter release recommends: v6.0.2 for esp-matter 1.6.1,
  v5.5.5 for 1.6.0.
- Put `CONFIG_IDF_TARGET="esp32s3"` into `sdkconfig.defaults`, then build with `idf.py build`.
- Flash and read logs with `idf.py -p <port> flash monitor`, over the USB port on the board itself.

## Options

`sdkconfig.defaults` also needs these options, because their defaults cause faults that are hard to
trace.

| Option | Value | With the default |
|---|---|---|
| `CONFIG_SPIRAM_SPEED_80M` | `y` | The PSRAM may be too slow for the LCD |
| `CONFIG_SPIRAM_XIP_FROM_PSRAM` | `y` | The picture breaks up during flash writes |
| `CONFIG_ESP_TASK_WDT_PANIC` | `y` | A hang is only logged, and the clock does not restart |
| `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` | `y` | A bad update stays |
| `CONFIG_SECURE_SIGNED_APPS_NO_SECURE_BOOT` | `y` | Unsigned updates are accepted |
| `CONFIG_USE_BLE_ONLY_FOR_COMMISSIONING` | `n` | BLE stays off for good once the clock is paired with Matter |
| `CONFIG_CHIP_ENABLE_PAIRING_AUTOSTART` | `n` | A clock without a Matter pairing turns BLE on at every start |
| `CONFIG_BT_NIMBLE_EXT_ADV` | `y` | Matter and Improv cannot both advertise |
| `CONFIG_USE_MINIMAL_MDNS` | `n` | Matter and the `.local` name of the LAN page block each other |

## Signing key

- The environment variable `NETBELL_SIGNING_KEY` holds the path of the signing key. The build passes
  it on as `CONFIG_SECURE_BOOT_SIGNING_KEY` and signs the image.
- Without the variable, the build still succeeds, with `CONFIG_SECURE_BOOT_BUILD_SIGNED_BINARIES`
  off, and warns that the image is unsigned.
- The build never creates a key. Create it once with the tool from ESP-IDF:
  `espsecure generate-signing-key --version 2 --scheme rsa3072 <path>`.
- Signing needs no secure boot in hardware. Do not enable hardware secure boot or flash encryption,
  because both burn eFuses, which cannot be undone.

## Version

An image has the output of `git describe` as its version, and the clock only installs an image whose
version differs from its own. So commit before you build an image for an update.

## Tests

Everything that needs no hardware is tested on the PC. `nix develop` provides the tools.

```sh
cmake -G Ninja -S test -B build-test
cmake --build build-test
ctest --test-dir build-test
```

The driver tests run the Wi-Fi and motor implementations with simulated ESP-IDF events, timers and
PWM output. They check the motor startup and cutoff, and can deliver a late timeout after a new ring
or connection attempt has begun.

The LAN page tests use a simulated clock. Run `python3 test/lan_page/run.py` with Firefox installed.
It starts a server on the loopback interface and uses a temporary browser profile. To include this
test in CTest, pass `-DNETBELL_FIREFOX="$(command -v firefox)"` when configuring the test build.

To watch the tests in another browser, run `python3 -m http.server --bind 127.0.0.1` at the
repository root and open [the browser test](http://127.0.0.1:8000/test/lan_page/editor.html). The
last line should say `DONE`.
