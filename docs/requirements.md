# Requirements

## Bell

- A ring command is a whole number of seconds, or `stop`. Anything else is ignored.
- A ring lasts **30 seconds at most**, whatever started it. Longer requests are cut to 30.
- A new command during a ring starts a new ring and replaces the time that is left.
- The limit holds even if the firmware hangs, and any restart leaves the motor off.
- Pressing the button stops the bell at once.
- While the slide switch is off, nothing rings. Switching it off during a ring stops the bell.

## Alarms and time

- Alarms are stored in the clock and **ring without a network**. They can be set on the LAN page and
  over BLE. What an alarm can do is in [alarms.md](alarms.md).
- The time comes from SNTP.
- A restart keeps the time, but a power cut loses it until SNTP works again.
- While the time is unknown, no alarm rings. The display shows the clock face without the time: no
  hands, digits or date.

## Display

- Shows the time on a clock face. The face can be replaced without a firmware update, see
  [clock-faces.md](clock-faces.md). The clock holds one face at a time.
- Shows the name of an alarm while it is active.
- Shows in setup mode the Matter pairing code, both as a QR code and as digits, and the address and
  password of the LAN page. The address appears as a name and as an IP address, because some phones
  cannot open `.local` names.
- Shows when something needs attention: no Wi-Fi, no connection to the MQTT broker, setup mode,
  update in progress.
- All texts on the display and the LAN page are in Japanese, and alarm names can be Japanese too.
  The display therefore needs a font with kana and the common kanji (JIS level 1), which LVGL's own
  fonts do not have. At 24 pixels and 2 bits per pixel, it takes about 400 KB.

## Speaker

- Plays short sounds for three events: setup mode started, success, and failure. The last two tell
  the user how a step in setup mode went, such as connecting to Wi-Fi.
- Outside setup mode these sounds stay silent, so an automatic update at night makes no noise.
- Also plays the uploaded sound, see [clock-faces.md](clock-faces.md#sound-file), but
  **only on command**, over MQTT, the LAN page or BLE. This works at any time, once per command and
  with the volume from the settings. A new command starts the sound from the beginning.
- **The bell and the speaker never run together**, because both could pull down the supply. A ring
  ends the sound, and a command to play is ignored during a ring.
- While the slide switch is off, the uploaded sound does not play. Switching it off stops the sound.

## Button

A press does the first of these that applies:

1. The bell rings or an alarm is active: the bell stops. What happens to the alarm is in
   [alarms.md](alarms.md).
2. The uploaded sound plays: it stops.
3. The display asks about a reset: the clock resets.
4. Setup mode is on: it ends.

Holding on after such a press starts neither setup mode nor a reset. In all other cases only long
presses count, and the display shows what will happen while the button is held:

| Hold for | Then |
|---|---|
| 3 seconds and let go | Setup mode starts |
| 20 seconds | The display asks for confirmation. Another press within 10 seconds resets the clock and erases the settings, the alarms, the Wi-Fi network, the Matter pairing, the face and the sound. |

## Setup mode

- BLE is on **only in setup mode**. The setup service and Matter pairing are both open during that
  time. The setup service asks for no password, because only someone at the clock can start setup
  mode.
- It ends after 10 minutes without activity, or when the button is pressed.
- A clock without Wi-Fi settings starts in setup mode by itself.
- Alarms and ring commands work as usual in setup mode.

## Settings and alarms

- All reading and changing of settings and alarms goes through **one shared interface** inside the
  firmware. It checks and stores the values, and does not know which path a request came from.
- The LAN page and BLE are thin layers on top of it. Another path, such as MQTT, can then be added
  later without changing the core.
- Passwords can be changed over these paths, but not read.
- The Wi-Fi network is stored only in ESP-IDF's Wi-Fi driver, where Matter keeps it too. A second
  copy would go out of step.

| Setting | Values | Default |
|---|---|---|
| Identifier | up to 20 lowercase letters, digits and hyphens | the last four hex digits of the MAC address |
| Time zone | POSIX format | `JST-9` |
| Volume | 0 to 100 % | 50 %, still to be tuned on the hardware |
| Bell strength | 0 to 100 %, where 0 % still rings the bell | 20 %, still to be tuned on the hardware |
| Display brightness | 0 to 100 %, where 0 % is dark but still readable | 100 % |
| MQTT broker | address, port, user name and password | none, MQTT stays off |
| Update address | HTTPS address of the firmware image | none, no automatic updates |
| LAN page password | text | random, made at the first start |

## Connections

| Path | Used for |
|---|---|
| MQTT | Commands for the bell and the sound from anywhere (the main path) |
| Matter | Ringing from Google Home, and Wi-Fi setup |
| BLE | Setup, alarms, face and sound, and firmware updates without Wi-Fi |
| LAN page | Settings, alarms, face and sound, and status |

- Nothing else at home has to be running. Remote commands go through a cloud MQTT broker, not a home
  server or hub.
- The **identifier** in the settings lets several clocks run side by side.
- Check the certificates of the broker and the update server with ESP-IDF's certificate bundle.

### MQTT

- Standard MQTT over TLS, so that any broker works.

| Topic | Direction | Payload |
|---|---|---|
| `netbell/<identifier>/ring` | to the clock | The ring command: `10` rings for 10 seconds, `stop` stops the bell |
| `netbell/<identifier>/sound` | to the clock | `play` or `stop`, for the uploaded sound. Anything else is ignored. |
| `netbell/<identifier>/state` | from the clock, retained | `{"online": true, "ringing": false, "switch": true}` |

- Publish the state on every change. Use the MQTT last will, retained as well, to publish
  `{"online": false}` when the connection is lost.
- **An old command never rings the bell or plays the sound.** Ignore retained messages, and use a
  clean session so that the broker does not queue commands while the clock is offline. Connect anew
  after every loss of Wi-Fi, and set the keep-alive to 30 seconds. Otherwise a command sent during a
  dropout can arrive minutes later.

### Matter

- Built with esp-matter, over Wi-Fi.
- The clock is a **Chime** (Matter 1.5), a device type that
  [esp-matter supports](https://github.com/espressif/esp-matter/blob/main/SUPPORTED_DEVICE_TYPES.md).
  It offers one sound, the bell. `PlayChimeSound` rings it for 5 seconds.
- Each clock has its own random pairing code. By default every device has the same one. The
  [light_switch example](https://github.com/espressif/esp-matter/tree/main/examples/light_switch) of
  esp-matter shows how to change it.
- The clock is not certified, so it uses a test vendor ID. Google Home accepts it only if the same
  vendor and product ID are registered in the
  [Google Home Developer Console](https://developers.home.google.com/matter/test).

### BLE setup service

- Sets up Wi-Fi, MQTT, alarms and the other settings, and updates the firmware when Wi-Fi is not
  available.
- The firmware defines the BLE interface and does not depend on any client. [ble.md](ble.md)
  describes the interface, because a separate project, a web page for phone browsers (Web
  Bluetooth), will be built against it.
- Shares one BLE stack with Matter, which can host
  [extra services](https://project-chip.github.io/connectedhomeip-doc/platforms/esp32/ble_settings.html)
  (`ConfigureExtraServices`).
- Follows the [Improv Wi-Fi](https://www.improv-wifi.com/ble/) standard for the Wi-Fi part, because
  web tools for it already exist. Improv fills a whole advertisement and forbids the scan response,
  so it needs a second one beside Matter's. The page on extra services shows how, but make it a
  legacy advertisement, because phones may not see an extended one.

### LAN page

- A page on the local network for settings and alarms, at `http://netbell-<identifier>.local`.
  Matter sets the clock's main mDNS name, so add this one as a delegated host name with the clock's
  IP address.
- Asks for a password. Besides the settings, it offers a test ring and diagnostics: firmware
  version, result of the last update, uptime, last reset reason, Wi-Fi signal and MQTT state.
- Logging out clears the cookie for this browser at this address. Changing the LAN password ends all
  sessions, including those at other addresses.
- Status refreshes pause while the page is hidden and resume as soon as it is visible. On a slow
  connection the page waits for the pending refresh and retries lost alarm lists. Commands that
  change the clock are never retried automatically.
- Saves only the settings edited on the page. An empty password field keeps the current password. A
  separate checkbox clears the MQTT password.
- Takes finished files for the face and the sound, and can bring back the default face. It does not
  convert images or audio, that is up to the app.

## Firmware updates

- Automatic over Wi-Fi. Once a day the clock reads the version of the image at the update address,
  and installs it if it differs from the version that is running. BLE is the fallback.
- Follow at most five redirects, all over HTTPS. If a version check fails (including a read timeout
  of 20 seconds), try again in an hour. During the five-minute trial the clock retries sooner.
- Once the version check succeeds, give up on a stalled download after five consecutive 20-second
  read timeouts. Receiving more data resets the count.
- Changing or clearing the update address during a download cancels it before boot selection. Check
  a newly set address as soon as possible, even when re-enabling the same address.
- **A bad update must undo itself**, because the USB port is out of reach once the clock is
  assembled. A new image has 5 minutes to show that it can take the next update: it must reach the
  update address or, after an update over BLE, start the setup service again. If it does not, or if
  the clock restarts before that, the previous image comes back. The clock never installs such a
  version again by itself.
- The clock records the version and how it arrived before selecting the new image for boot. If it
  cannot save that record it keeps the current image. A power cut between saving and selecting
  counts as a failed trial, so the version can still be retried manually over BLE.
- Accept only signed images, see [build.md](build.md#signing-key). The clock checks them with the
  key of the image it runs, so sign the first one too. Keep the signing key out of the repository,
  and do not lose it: without it, assembled clocks can no longer be updated.
- Treat the bootloader and the partition table as final once the clock is assembled. Rollback must
  therefore be enabled in the very first flash.
- Split the 8 MB of flash into two app slots of 3 MB each, and use the rest for data, with plenty of
  room for NVS. Check early that a build with Matter, BLE, TLS and the font fits into 3 MB and
  leaves enough internal RAM.
