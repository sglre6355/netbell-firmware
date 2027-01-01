# Clock face and sound

The clock holds **one face and one sound**. Both are files that a client sends to it, so they change
without a firmware update. A new file replaces the old one. Collections of faces belong into the
app, a separate project that also makes the files. Until it exists,
[tools/make_file.py](../tools/make_file.py) makes them on a PC.

Install Pillow for photos or GIFs. This command adds a digital clock to the first five seconds of a
GIF.

```sh
tools/make_file.py picture sky.gif sky.face --clock digital --seconds 5 --fps 10
```

The tool samples one frame at a time and stores repeated images only once. It accepts 1–15 frames
per second, a square size of 1–480 pixels and JPEG quality from 1 to 95. For sound, install ffmpeg
and use `tools/make_file.py sound input.wav clock.wav`. Choose an output path separate from the
input and any images referenced by the JSON file. The converter replaces an existing output only
after writing the new file in full.

Sound conversion stops once the result is too large to fit. It rejects empty and oversized sounds.
Use `--seconds` to select a shorter clip.

## Check files before uploading

The [PC test build](build.md#tests) also builds `check_file`. It runs the firmware parsers and
checks the upload sizes without touching the clock. It reads image headers without decoding the
pictures. These commands build and check the digital face.

```sh
tools/make_file.py face faces/digital.json digital.face
build-test/check_file digital.face
```

Give it several paths to check a whole collection. It exits with a nonzero status if any file fails.

## Where they are

Both lie in the partition `spare`, which has 1728 KB:

| Part | Offset | Size |
|---|---|---|
| Face | 0 | 1280 KB |
| Sound | 0x140000 | 448 KB, about 56 seconds |

- The firmware contains one **default face**, an analog one, as a file in the same format. It has no
  images, so it is small. It is [faces/analog.json](../faces/analog.json).
- If the partition holds no valid face, the firmware writes the default face there. This happens at
  the first start, after a factory reset, and after a power cut during an upload.
- If the flash cannot be read, the default face is available from memory. The clock leaves the saved
  face alone so it can try again. It also refuses to replace a face it cannot back up.
- There is no default sound. A factory reset erases the sound.
- The firmware reads the face into PSRAM and draws from there, because it cannot wait for the flash
  while something else is written to it. It does the same with a sound before it plays.

## Uploads

A file comes over the [LAN page](requirements.md#lan-page) or [BLE](ble.md#face-and-sound).

The LAN page shows how much the browser has sent. It waits for the clock to check the file before
allowing another upload or a face reset. A reset asks for confirmation.

1. If the start of the file already shows that it is not valid, the clock refuses it and keeps the
   old one. For example, an incompatible WAV format in the first 4 KB leaves the old sound intact.
   Files of 4 KB or less pass all checks in memory before the clock erases anything. Otherwise it
   writes the file to the partition piece by piece. The old face stays on the display and the old
   sound remains playable. If the previous sound cannot be loaded into PSRAM, the clock refuses its
   replacement before erasing anything.
2. After the last piece it checks the whole file. A valid face is shown at once, without a restart.
3. If the file is invalid or the connection breaks, the clock restores the previous file from PSRAM.
   A power cut or a flash failure during writing can still lose the old file.

**A face must not make the clock unusable.** If an error or a hang restarts the clock twice in a
row, each time within 10 minutes, the default face replaces the uploaded one.

## Face file

All numbers are 32 bits long, lowest byte first.

| Offset | Content |
|---|---|
| 0 | The letters `NBF1` |
| 4 | Size of the whole file in bytes |
| 8 | CRC-32 (as in zlib) of everything from offset 12 to the end |
| 12 | Size of the description in bytes, up to 16 KB |
| 16 | The description, a JSON object in UTF-8 |
| then | The images, one after the other |

```json
{
  "name": "海",
  "images": [{"offset": 0, "size": 48211}, {"offset": 48211, "size": 3120}],
  "layers": [
    {"type": "image", "image": 0},
    {"type": "hand", "shows": "hour", "length": 100, "width": 12, "color": "#F5F0E1"},
    {"type": "hand", "shows": "minute", "image": 1, "pivot_x": 10, "pivot_y": 150},
    {"type": "notes", "y": 280, "width": 272}
  ]
}
```

- `name` has up to 32 characters.
- `images` tells where each image is, counted from the end of the description. Layers name an image
  by its place in this list, starting with 0. Entries can share the same offset and size.
- `layers` lists what to draw, from the back to the front, up to 32 layers. The background is black.

### Images

- **JPEG** (baseline, not progressive) for everything without transparency, **PNG** for the rest.
- An image has at most 480×480 pixels. Only the image for `digits` may be up to 2048 pixels wide.
- All images outside an animation stay decoded in PSRAM. They may take 1.5 MB together, with 2 bytes
  for each pixel of a JPEG and 4 for each pixel of a PNG. An image that several layers use counts
  for each of them.
- **There is no GIF.** The app turns a GIF into an animation of JPEG images. This needs only one
  decoder in the clock and no buffer for a transparent picture. Simple drawings may get larger by
  it, so the app should show the size before the upload.

### Layers

`x` and `y` are the centre of a layer in pixels, 240 by default. The display has 480×480 pixels, but
only the circle inside it is visible. Colours look like `#F5F0E1`. All numbers are whole ones:
positions, also `pivot_x` and `pivot_y`, from -480 to 960, and lengths from 1 to 480.

| `type` | Draws | Fields |
|---|---|---|
| `image` | An image | `image` |
| `animation` | Images in turn, again and again. Only one for each face, only JPEG, and all of the same size. | `first`, `count`: the images; `fps`: 1 to 15 |
| `ticks` | Lines around the centre | `count`: 1 to 360; `radius` (outer end), `length`, `width`, `color` |
| `numerals` | The numbers 1 to 12 around the centre | `radius`, `font`, `color` |
| `hand` | A hand | `shows`: `hour`, `minute` or `second`; then either `length`, `width`, `color` for a line, or `image`, `pivot_x`, `pivot_y` for an image that points up |
| `circle` | A filled circle | `radius`, `color` |
| `text` | Text in a font of the firmware | `shows`, `font`, `color` |
| `digits` | Digits from an image | `shows`, `image`: 11 cells of the same width in one row, `0` to `9` and the colon |
| `notes` | The end of a snooze or that the switch is off, and the next alarm. Here `y` is the upper edge. | `width` |

- `shows` of `text` and `digits` is `time` (`7:05`), `hour`, `minute` or `second`. Of `text` it can
  also be `date` (`12月28日(月)`).
- `font` is the height in pixels: 24, 40 or 120. The fonts 40 and 120 have only digits, colon and
  hyphen, so `date` needs 24. For any other look, the app draws the digits into an image for
  `digits`.
- An animation leaves out images when drawing takes too long. How many images per second the clock
  manages has not been measured on the hardware yet.

A face is valid if the size and the CRC are right, the description follows these rules, and the
start of every image fits its format and the limits. If an image cannot be decoded later, its layer
is missing.

## Sound file

A WAV file with IMA ADPCM (format `0x0011`), one channel, 16,000 Hz, 4 bits per sample and blocks of
256 bytes. The app converts any other audio file. This takes about 8 KB per second, like an MP3 with
64 kbit/s, but needs almost no memory to decode.

When the sound plays is in [requirements.md](requirements.md#speaker).

## Who draws what

- **A face draws only the clock.** It gets the time and the next alarm as plain data.
- While the time is unknown, such as after a power cut, the layers `hand`, `text` and `digits` are
  hidden, and `notes` shows no next alarm. All other layers stay.
- **The firmware draws everything else** on a layer above the face: warnings, the name of an active
  alarm, setup mode and the progress of an update. The texts of this layer appear 90 to 185 pixels
  from the top, so keep the texts of a face out of that area.
