# netbell firmware

netbell is a twin-bell alarm clock with a round LCD for a face. The bell rings at alarm times stored
in the clock, and on command over the network, even from outside the home.

These documents say what the firmware must do and describe the hardware it runs on.

| Document | Contents |
|---|---|
| [requirements.md](requirements.md) | What the firmware must do |
| [alarms.md](alarms.md) | What an alarm can do, snooze included |
| [clock-faces.md](clock-faces.md) | The files for the clock face and the sound |
| [ble.md](ble.md) | How a client sets up the clock over BLE |
| [hardware.md](hardware.md) | Pins, startup order, and how to drive each part |
| [display.md](display.md) | LCD init sequence and timing |
| [build.md](build.md) | Tool versions, build options and the signing key |
