# BLE setup service

A client, such as a web page in a phone's browser, sets up the clock over BLE. The clock offers two
services:

| Service | UUID | Used for |
|---|---|---|
| [Improv Wi-Fi](https://www.improv-wifi.com/ble/) | `00467768-6228-2272-4663-277478268000` | The Wi-Fi network |
| netbell | `185150d3-2c53-49ed-ae23-064a5d3f1760` | Settings, alarms, commands, face, sound and firmware |

## Connection

- Both services are open only in [setup mode](requirements.md#setup-mode). When it ends, the clock
  closes the connection. Every read and write counts as activity and keeps setup mode on.
- There is no password and no Bluetooth pairing.
- The clock advertises the Improv service, together with Improv's service data. The scan response
  holds its name, `netbell-<identifier>`, as it was when setup mode started. The advertisement ends
  when a client connects, and starts again when that client leaves.
- **The Bluetooth address is random and changes with every start of setup mode.** So look for the
  clock again after it has restarted.

With Web Bluetooth, find the clock by the Improv service, and name the other one as well, because
the browser blocks all others:

```js
const device = await navigator.bluetooth.requestDevice({
  filters: [{ services: ["00467768-6228-2272-4663-277478268000"] }],
  optionalServices: ["185150d3-2c53-49ed-ae23-064a5d3f1760"],
});
```

## Wi-Fi

The clock follows Improv Wi-Fi with these choices:

- It starts in the state "authorized", because only someone at the clock can start setup mode.
- It knows the commands "send Wi-Fi settings" (1) and "device info" (3).
- The result of the Wi-Fi settings is the address of the LAN page as `http://<IP address>`.
- If the clock cannot connect within half a minute, it reports the error "unable to connect" and
  goes back to the network from before.
- Sending new settings during a connection attempt replaces it. The new network has its own
  half-minute timeout. If it fails, the clock returns to the network it used before either attempt.

## Requests

The netbell service has these characteristics:

| Characteristic | UUID | Access |
|---|---|---|
| Request | `185150d3-2c53-49ed-ae23-064a5d3f1761` | write with response |
| Response | `185150d3-2c53-49ed-ae23-064a5d3f1762` | notify |
| Firmware | `185150d3-2c53-49ed-ae23-064a5d3f1763` | write with response |
| Face and sound | `185150d3-2c53-49ed-ae23-064a5d3f1764` | write with response |

Turn on the notifications of the response characteristic first. Then write a request, which is a
JSON object. The clock sends one response to each request, also a JSON object, in the order of the
requests. All text is UTF-8.

**Requests and responses travel in pieces**, because a write or a notification holds little. Every
piece starts with one byte that is not part of the text:

| Bit | Meaning |
|---|---|
| 0 | This is the first piece |
| 1 | This is the last piece |

So a text that fits into one piece starts with the byte 3. A piece has at most 512 bytes, this byte
included. Join the bytes of all pieces before you decode them, because a character can lie across
two of them. A request can have up to 8 KB. Send exactly one object with unique field names. Strings
must not contain a zero character, even as `\u0000`.

Long responses such as a full list of alarms arrive in short bursts. Wait for the last piece even if
there is a pause. While too many pieces are waiting, the clock refuses a write with the error code
`0x11`. Write the same piece again a little later.

The field `op` names what to do:

| `op` | More fields of the request | Fields of the response |
|---|---|---|
| `get_status` | | `status` |
| `get_settings` | | `settings` |
| `set_settings` | `settings` | |
| `get_alarms` | | `alarms`, `alarm_revision` |
| `put_alarm` | `alarm`, optional `alarm_revision` for an edit | `id` |
| `delete_alarm` | `id`, optional `alarm_revision` | |
| `ring` | `seconds` | |
| `stop` | | |
| `snooze` | | |
| `play_sound` | | |
| `stop_sound` | | |
| `reset_face` | | |

Every response also has the field `ok`. If it is `false`, nothing has changed, and `error` tells
why:

| `error` | Meaning |
|---|---|
| the name of a field | Its value does not fit, or the field does not exist |
| `json` | The request is not a JSON object, or it is too long |
| `op` | There is no such operation |
| `id` | There is no alarm with this ID |
| `alarm_revision` | The list number is invalid, the clock restarted or the original alarm no longer exists |
| `full` | There are 50 alarms already |
| `sound` | There is no sound to play |
| `no_snooze` | No alarm is active, it is already snoozing, or it has no snoozes available |
| `storage` | The clock could not store the change. If the request has several settings, some of them may have changed all the same |

```json
{"op": "put_alarm", "alarm": {"hour": 7, "minute": 0, "schedule": "weekdays", "weekdays": [1, 2, 3, 4, 5]}}
{"id": 1, "ok": true}
{"op": "set_settings", "settings": {"volume": 200}}
{"ok": false, "error": "volume"}
```

Ignore fields that you do not know, because later versions may add some. The
[LAN page](requirements.md#lan-page) sends the same requests, as `POST /api`.

### Settings

`set_settings` changes only the fields that the request contains. What they mean is in
[requirements.md](requirements.md#settings-and-alarms).

| Field | Value |
|---|---|
| `identifier` | 1 to 20 lowercase letters, digits and hyphens |
| `time_zone` | text in POSIX format, up to 64 characters |
| `volume`, `bell_strength`, `brightness` | 0 to 100 |
| `mqtt_host` | host name or IPv4 address, up to 128 characters, empty to turn MQTT off |
| `mqtt_port` | 1 to 65535, 8883 by default |
| `mqtt_user` | up to 128 characters |
| `mqtt_password` | up to 256 characters, cannot be read |
| `update_url` | an address that starts with `https://`, up to 256 characters, or empty |
| `lan_password` | 1 to 64 characters, cannot be read |

### Alarms

`put_alarm` without an `id` adds an alarm, and the response tells its ID. With an `id` it changes
that alarm, and every field that is left out keeps its value. Limits and defaults are in
[alarms.md](alarms.md).

The `alarm_revision` number in the list also appears in the status. It starts at a random value on
each boot. Keep the exact JSON integer (up to 15 decimal digits) and read the list again when it
changes or on a new connection. After a restart, select the alarm again before editing or deleting
it. The clock rejects revisions from the previous boot.

When editing or deleting an alarm, send the revision of the list from which the alarm was chosen.
For example, `{"op":"delete_alarm","id":2,"alarm_revision":7}` deletes alarm 2 only if it has kept
that ID since revision 7. If another client deleted it and added a different alarm in the same slot,
the request fails. Changes to other fields of the original alarm are fine. Omit the revision when
adding a new alarm or making a copy. Clients that omit it on edits and deletions still address
whichever alarm has that ID now.

| Field | Value |
|---|---|
| `id` | 1 to 50 |
| `enabled` | `true` or `false` |
| `name` | text |
| `hour`, `minute` | numbers, needed for a new alarm |
| `schedule` | `once`, `date` or `weekdays` |
| `date` | such as `"2026-12-28"`. Needed for the schedule `date`, where it must not be over. For `once` the clock works it out. |
| `weekdays` | list of numbers from 0 (Sunday) to 6 (Saturday), for the schedule `weekdays` |
| `paused_until` | a date or `null`, for the schedule `weekdays` |
| `ring_seconds`, `pause_seconds`, `rings` | numbers |
| `snooze` | `true` or `false` |
| `snooze_minutes`, `snoozes` | numbers |

### Ring commands

`ring` rings for this many `seconds`, but never for more than 30. `stop` stops the bell and ends an
active alarm. While the slide switch is off, the clock accepts `ring` but stays silent.

`snooze` stops the bell and postpones the next round of an active alarm for its configured number of
minutes. It also works between rings. If no snooze is available it leaves the bell and alarm alone.
Repeating the command during a snooze cannot extend it.

`play_sound` plays the uploaded sound once, and `stop_sound` stops it. The clock also accepts
`play_sound` while the bell rings or the slide switch is off, but stays silent. `reset_face` brings
back the default face.

### Status

| Field | Value |
|---|---|
| `time` | local time, such as `"2026-12-28T06:30:00"`, or `null` while it is unknown |
| `next_alarm` | `null`, or an object with `time` and `name` |
| `active_alarm` | name of the active alarm, or `null` |
| `snooze_until` | local time, or `null` |
| `snooze_minutes` | length of the snooze available now, or `null` when `snooze` would be refused |
| `alarm_revision` | changes when the alarm list changes, even for a disabled alarm |
| `ringing` | whether the bell rings |
| `switch` | whether the slide switch is on |
| `wifi` | whether the clock has a connection |
| `address` | IP address, empty without a connection |
| `signal` | strength of the Wi-Fi signal in dBm |
| `mqtt` | `off`, `connecting` or `connected` |
| `face` | name of the clock face |
| `sound` | whether there is an uploaded sound |
| `playing_sound` | whether the uploaded sound is playing |
| `setup_mode` | whether setup mode is open |
| `update_progress` | percentage from 0 to 100, 0 while the size is unknown, or `null` when idle |
| `version` | version of the firmware |
| `last_update` | result of the last update, a text for the user, empty if there was none |
| `uptime` | seconds since the last restart |
| `restart_reason` | reason for that restart, a text for the user |

## Face and sound

The files are described in [clock-faces.md](clock-faces.md). They go to the characteristic for face
and sound. The first byte of a write tells what follows:

| First byte | Then |
|---|---|
| 0 | One byte, 1 for a face or 2 for a sound, then the size of the file in bytes, as a 32-bit number, lowest byte first. This starts an upload. |
| 1 | The next 1 to 511 bytes of the file |

Wait for the response to each write before the next one. If the last write succeeds, the clock has
checked and stored the file. It does not restart.

If the clock refuses a write, it answers with the error code `0x80` and drops the file. The same
happens to an unfinished file when the connection ends. The clock takes only one upload at a time,
over BLE or the LAN page.

The LAN page sends the same files as the body of `POST /face` and `POST /sound`. The response is a
JSON object with `ok`, and with `error` if it is `false`: `file` for a file that is not valid or too
large, `busy` during another upload, or `storage`.

## Firmware

The image goes to the firmware characteristic. Until the transfer ends or the client disconnects,
only that client can replace the pending image. The first byte identifies the type of write.

| First byte | Then |
|---|---|
| 0 | Size of the image in bytes, as a 32-bit number, lowest byte first. This starts an upload. |
| 1 | The next 1 to 511 bytes of the image |

1. Start the upload, then write the image from its beginning to its end. Wait for the response to
   each write before the next one.
2. The response to the last write takes a few seconds, because the clock first checks the size and
   the [signature](build.md#signing-key) of the image. If the write succeeds, the image is
   installed.
3. The clock restarts by itself about two seconds later. If the bell rings, or an alarm is active or
   due within 10 minutes, it waits until that is over.
4. After the restart, the clock starts setup mode by itself. Look for it and connect to it again.
   `get_status` then tells the new `version`.

If the clock refuses a write, it answers with the error code `0x80` and drops the image. The same
happens to an unfinished image when the connection ends. `last_update` in the status then tells why,
and the upload has to start from the beginning.

The clock does not accept an upload while it installs an update by itself or tries out a new image.
It also refuses a file with the same version as the running firmware. A different version that
failed an earlier trial can still be retried over BLE.

A new image has to prove itself, see [requirements.md](requirements.md#firmware-updates). If it does
not manage to start setup mode, the previous image comes back within minutes.
