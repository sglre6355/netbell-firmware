# Hardware

The clock runs on a Waveshare ESP32-S3-LCD-Driver-Board (ESP32-S3-WROOM-1-N8R8: 8 MB flash, 8 MB
octal PSRAM), powered with 5 V over USB-C. There is no battery and no RTC chip.

```mermaid
flowchart TB
    button["Button"]
    slide["Slide switch"]
    board["ESP32-S3 board"]
    lcd["Round LCD"]
    driver["Motor driver<br/>TC78H653FTG"]
    motor["Bell motor"]
    rc["RC filter<br/>16 kHz"]
    amp["Amplifier<br/>PAM8012"]
    speaker["Speaker"]

    button -->|EXIO5| board
    slide -->|GPIO44| board
    board -->|RGB,<br/>init SPI| lcd
    board -->|GPIO2: PWM| driver
    driver --> motor
    board -->|GPIO16: audio<br/>GPIO1: inverted| rc
    rc --> amp
    amp --> speaker
```

## Pins

| Function | GPIO |
|---|---|
| LCD init: data, clock, chip select | 1, 2, 42 |
| Bell motor PWM, after LCD init | 2 |
| LCD: PCLK, DE, VSYNC, HSYNC | 41, 40, 39, 38 |
| LCD red: R1 to R5 | 46, 3, 8, 18, 17 |
| LCD green: G0 to G5 | 14, 13, 12, 11, 10, 9 |
| LCD blue: B1 to B5 | 5, 45, 48, 47, 21 |
| Backlight brightness | 6 |
| I2C: SDA, SCL | 15, 7 |
| Audio output | 16 |
| Audio output inverted, after LCD init | 1 |
| Slide switch | 44 |
| USB: D−, D+ | 19, 20 |
| Taken by the PSRAM, do not use | 35, 36, 37 |
| Unused | 0, 4, 43 |

More pins sit on a TCA9554 I/O expander at I2C address `0x20`. EXIO1 is bit 0, EXIO2 is bit 1, and
so on.

| Function | Pin |
|---|---|
| Backlight enable | EXIO2 |
| LCD reset, active low | EXIO3 |
| Button: low = pressed | EXIO5 |

## Startup order

GPIO1 is first the LCD's init data line and then an audio output, so start the audio after the LCD
init. GPIO2 is first the LCD's init clock and then the motor's PWM. The motor driver is always on,
so it gets the clock pulses too. Keep them far below 1 µs, as the firmware does, or they may tap the
bell.

1. Set up the I/O expander, because the LCD's reset and the backlight depend on it. Write its output
   register before its direction register, because outputs default to high.
2. Reset and initialise the LCD as described in [display.md](display.md).
3. Drive GPIO42 high and leave it high. The LCD then ignores GPIO1 and GPIO2.
4. Hand GPIO2 to the PWM at 0 % duty.

After that the bell is ready, and everything else can start in any order.

## Bell motor

- To ring, start the PWM. To stop, set it to 0. The driver's standby pin is wired to 5 V, so the
  driver is always on.
- A restart stops the motor, because it releases GPIO2, and the driver has a pull-down on its input.
- The motor is made for 1.5 V but gets 5 V here. Start with 10 ms at 100 %, then run at a low duty.
  Without this burst the motor may only hum at the lowest strength, and a longer one makes a weak
  ring start too fast. About 20 % at 500 Hz should match its original speed (calculated), so tune
  from there.
- Do not raise the frequency much. The driver lets the motor coast while the PWM is low, so at 20
  kHz the current never builds up, and the motor may not turn at all below 50 %.
- The PWM keeps running when the firmware hangs. Let the task watchdog guard the code that stops the
  bell, so that a hang restarts the clock and stops the motor. Arm the burst and cutoff timers
  before starting PWM. Restart if either timer fails to start or a PWM change fails.
- The motor turns one way only. It cannot be reversed or braked.
- After an overcurrent the driver stays off **until the clock is unplugged**. The firmware can
  neither notice nor end that, and the bell stays silent until then.

## Audio

- **Do not use the PDM converter of the ESP32-S3.** It chirps or hisses audibly even while it sends
  silence, whatever its clock and dither settings are. A regular pulse on the same pins is silent.
- So the firmware turns the samples into pulses itself: 5 million per second, and the sound changes
  their width. The rounding of the widths is shaped like in a sigma-delta converter, which moves its
  noise above the audible range. I2S0 sends the finished bits in standard mode with 40 Mbit/s.
- Keep that noise low around 250 kHz too. The amplifier switches at this frequency, so it can turn
  noise from there into sound. This is why each pulse gets its own width.
- **Make each sample on its own, when it is due.** Each time the CPU works, the supply shakes a
  little, and the speaker makes that audible. At 16,000 times per second nobody hears it, but with 8
  samples at a time it was a clear tone of 2 kHz, even in silence.
- A timer wakes the task for that, not the interrupt of the DMA. A DMA interrupt for every sample
  can come too late and get lost, and then an old sample is repeated.
- Let the DMA repeat its content when new data comes too late, and never let it send zeros. Silence
  is a duty of 50 %, so zeros are a loud pop.
- **Send the same signal to GPIO16 and, inverted, to GPIO1.** The amplifier takes the difference of
  the two. The pulses switch between ground and the supply, so each pin alone carries the supply's
  noise: a whine from the display and ticks from BLE. Most of it is the same on both pins and
  cancels out, but the rest of the whine is still audible. The LCD driver has to avoid it, see
  [display.md](display.md#tips).
- The amplifier's gain is fixed and high (18 dB), and a resistor divider passes about 18 % of the
  difference to it. The volume is **limited in software**: at 5 V the amplifier clips at about the
  full scale (calculated).
- The amplifier cannot be muted. Connect both pins to I2S0 only while a sound plays, and otherwise
  **drive both low**. A floating pin can pick up the signals next to it, and a high pin carries the
  supply's noise.
- **Never let the pins jump between low and the level of silence.** The resistors of the two pins
  are not quite equal, so even a jump of both is a pop. Move both slowly with the same PWM before
  and after each sound, and fade out a sound that is stopped. Before starting the motor, wait for
  the speaker task to confirm that both pins are low.
- During the LCD init, give GPIO16 the same bits as GPIO1, or the amplifier plays them.
  **Change both in one register write.** Two calls of `gpio_set_level` are 0.2 µs apart, and that is
  audible. Also keep them high only for a moment in each bit, with 10 µs between the bits.

## Button and slide switch

- Poll the button about every 20 ms and debounce it. The expander has its own pull-up, but its
  interrupt line is not connected.
- The slide switch connects GPIO44 to GND in its on position, so low means on. Enable the internal
  pull-up.
- The switch does not cut the motor's power. Only the firmware keeps the bell silent.
- GPIO44 is also the UART0 input, so send logs to USB-Serial-JTAG instead of UART0.

## Limits

- **Power:** the motor's start (up to about 0.7 A), Wi-Fi and loud audio together may pull the
  supply down. Do not play loud audio while the motor starts. Keep brownout detection on at its
  default threshold: the ESP32 runs on about 3.2 V (calculated), so a higher threshold voltage could
  reset it for no reason.
- **Radio:** the steel case may weaken Wi-Fi and BLE.
- **USB ports:** either port powers the whole clock. Only the board's own port carries data. While
  it is plugged in, the [backlight](display.md#backlight) runs above its rating.
- **Access:** once the clock is assembled, the board's own USB port, BOOT and RESET are out of
  reach.

## Check before assembly

- The picture stays clean while GPIO42 is high and the PWM runs on GPIO2 or a sound on GPIO1.
- The motor stays still from power-on until the first ring, and after a forced restart during a
  ring.
- The lowest bell strength still rings the bell, every time.
- The speaker makes no noise while nothing plays, also during Wi-Fi and BLE traffic.
- The clock keeps running when the motor starts during Wi-Fi traffic and audio.
- Setup over BLE still works after the clock was paired with Matter.
- A bad firmware image undoes itself, both over Wi-Fi and over BLE.

## Datasheets

- [Board schematic](https://files.waveshare.com/wiki/ESP32-S3-LCD-Driver-Board/ESP32-S3-LCD-Driver-Board-Sch.pdf)
- [TCA9554 I/O expander](https://www.ti.com/lit/gpn/tca9554)
- [TC78H653FTG motor driver](https://akizukidenshi.com/goodsaffix/TC78H653FTG_datasheet_ja_20190129.pdf)
  (Japanese)
- [PAM8012 amplifier](https://diodes.com/datasheet/download/PAM8012.pdf)
