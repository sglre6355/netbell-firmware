# Display

The LCD is a 2.1-inch round IPS panel, HL021TWV9009A, with 480×480 pixels, an ST7701S controller and
no touch. Only the circle inside the square frame is visible. In the clock, the flat cable is at the
bottom.

The init sequence and timing below are confirmed on the hardware. **Use them as they are.**
Sequences for other ST7701S panels, including Waveshare's own 2.1-inch one, do not work on this
panel.

## Reset

Pull EXIO3 low for 20 ms, set it high, then wait 120 ms.

## Init sequence

Send it over the LCD's 3-wire init SPI ([pins](hardware.md#pins)). Each transfer has 9 bits: first a
0 for a command or a 1 for a parameter, then the byte. In the list, each line is one command
followed by its parameters, in hex.

```text
FF 77 01 00 00 13            # Bank 3
EF 08
FF 77 01 00 00 10            # Bank 0
C0 3B 00
C1 0C 02
C2 30 06
CC 10
CD 08                        # added
B0 00 0E 56 0D 10 05 05 07 07 22 04 13 12 6B 73 FF
B1 00 0E 56 0D 10 05 05 07 07 22 04 13 12 6B 73 FF
FF 77 01 00 00 11            # Bank 1
B0 75
B1 41
B2 89
B3 80
B5 49
B7 85
B8 32
C1 78
C2 78
D0 88
# wait 100 ms
E0 00 00 02
E1 05 C0 07 C0 04 C0 06 C0 00 44 44
E2 10 10 33 33 EC C0 00 00 EC C0 00 00 00
E3 00 00 11 11
E4 44 44
E5 09 F1 10 FA 0B F3 10 FA 05 ED 10 FA 07 EF 10 FA
E6 00 00 11 11
E7 44 44
E8 08 F0 10 FA 0A F2 10 FA 04 EC 10 FA 06 EE 10 FA
EB 02 01 E4 E4 44 88 00
ED FF 04 56 7F BA 2F FF FF FF FF F2 AB F7 65 40 FF
EF 10 0D 04 08 3F 1F
FF 77 01 00 00 00            # end of banks
3A 66                        # added
11                           # sleep out
# wait 120 ms
29                           # display on
35 00
36 00
```

This is the panel maker's sequence plus the two lines marked `added`. Without `CD 08` the colours
are wrong.

## RGB timing

| Setting | Value |
|---|---|
| Pixel clock | 18 MHz |
| HSYNC pulse, back porch, front porch | 20, 60, 60 |
| VSYNC pulse, back porch, front porch | 4, 20, 20 |
| Pixel format | RGB565, little-endian |

- **A line must be at least 608 clocks long**, porches included, because of `C2 30 06` in the init
  sequence. It is 620 here. On a shorter line, every row shows the same averaged picture.
- Leave the polarity flags of the ESP-IDF RGB panel driver at their default of 0. According to the
  panel's data sheet, HSYNC and VSYNC are active low, DE is active high, and the panel reads the
  data on the rising clock edge.

## Backlight

The backlight is always on. Set EXIO2 high, and set the brightness with a PWM on GPIO6: the longer
it is high, the darker the display. The board's filter turns the PWM into a steady voltage, so the
light does not flicker. Use 40 kHz, which nobody hears and the filter smooths well.

The driver circuit holds the LED current at about 40 mA while GPIO6 is low. While it is high, the
circuit aims at 8 to 9 mA, but it can only raise the supply voltage, not lower it, and that voltage
alone already drives more through the LEDs. So roughly 70 % of the light is left (calculated). This
depends strongly on the voltage of the LEDs: 0.1 V more or less means 40 % or nearly all of it.

That is too bright for the night. So the [brightness setting](requirements.md#settings-and-alarms)
also makes the picture itself darker, down to a quarter of its colour values at 0 %. Black areas get
darker only with the backlight.

This works only on power from the USB-C connector on the back. The board's own USB port supplies a
higher voltage, which the driver circuit cannot limit. About 190 mA then flows through the LEDs,
whatever the two pins do, while their rating is 80 mA (calculated). A few hours of development like
this are fine, but do not leave the display on for days.

## Tips

- Use the bounce buffers of the ESP-IDF RGB panel driver from the start. Without them the picture
  may drift during Wi-Fi traffic.
- **Give a bounce buffer one line.** The driver copies a whole buffer from the PSRAM at once, and
  while a sound plays, the speaker picks up these bursts. With 10 lines they come at 2.9 kHz and are
  heard as a whine, with one line at 29 kHz, which nobody hears. The price is that an interrupt must
  not be late by more than about 30 µs. Otherwise the picture is disturbed until the next one.
- **Keep the wrapper around `gdma_link_mount_buffers` in `lcd.cpp`.** After a late interrupt, the
  driver starts the next picture from a separate DMA descriptor for the first line. ESP-IDF v6.0.2
  does not set the end mark (EOF) in it, so the interrupt for that line is missing. Without the
  wrapper, which sets the mark, one late interrupt would disturb all pictures until the clock
  restarts: the left 55 or so columns would show the content of two rows further up.
- Keep tests of other init values short. A wrong sequence left a temporary ghost image on the panel.
