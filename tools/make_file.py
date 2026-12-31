#!/usr/bin/env python3
"""Makes the files for the clock face and the sound that docs/clock-faces.md describes.

    tools/make_file.py picture photo.jpg sea.face             a picture or a GIF that fills the display
    tools/make_file.py picture wave.gif wave.face --clock analog --name 波
    tools/make_file.py face faces/digital.json digital.face    a face with everything that the clock can draw
    tools/make_file.py sound song.mp3 song.wav --seconds 20

Upload the result on the LAN page. Pictures need Pillow, sounds need ffmpeg.

The JSON file for "face" looks like the description in docs/clock-faces.md, with these differences:
"images" is missing, "image" of a layer is the name of an image file, and an animation has "file", the
name of a GIF, instead of "first" and "count". Its "fps" can be left out. The names are relative to the JSON
file. Images without transparency become JPEGs, all others PNGs.
"""

import argparse
import io
import json
import math
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib

DISPLAY = 480
LARGEST_FACE = 1280 * 1024
LARGEST_SOUND = 448 * 1024
FASTEST = 15  # images per second

HANDS = [
    {"type": "hand", "shows": "hour", "length": 100, "width": 12, "color": "#F5F0E1"},
    {"type": "hand", "shows": "minute", "length": 150, "width": 8, "color": "#F5F0E1"},
    {"type": "hand", "shows": "second", "length": 200, "width": 3, "color": "#FF7043"},
    {"type": "circle", "radius": 10, "color": "#FF7043"},
    {"type": "notes", "y": 280, "width": 272},
]
DIGITS = [
    {"type": "text", "shows": "time", "font": 120, "color": "#F5F0E1"},
    {"type": "text", "shows": "date", "y": 312, "font": 24, "color": "#F5F0E1"},
    {"type": "notes", "y": 334, "width": 340},
]
CLOCKS = {"none": [], "analog": HANDS, "digital": DIGITS}


def open_image(path):
    from PIL import Image

    return Image.open(path)


def encode(image, quality):
    """A JPEG, or a PNG if parts of the image are transparent"""
    output = io.BytesIO()
    image = image.convert("RGBA")
    if image.getextrema()[3][0] == 255:
        image.convert("RGB").save(output, "JPEG", quality=quality, subsampling="4:2:0", optimize=True)
    else:
        image.save(output, "PNG", optimize=True)
    return output.getvalue()


def fill_square(image, size):
    """Cuts the middle out of the image, on a black ground."""
    from PIL import Image, ImageOps

    image = image.convert("RGBA")
    ground = Image.new("RGBA", image.size, "black")
    return ImageOps.fit(Image.alpha_composite(ground, image), (size, size))


def read_animation(path, fps, seconds):
    """Measure the part we need, then decode one selected frame at a time."""
    from PIL import ImageOps, ImageSequence

    if fps is not None and (type(fps) is not int or not 1 <= fps <= FASTEST):
        sys.exit(f"fps must be an integer from 1 to {FASTEST}.")
    limit = seconds * 1000 if seconds else math.inf
    ends = []
    elapsed = 0
    with open_image(path) as animation:
        for frame in ImageSequence.Iterator(animation):
            elapsed += frame.info.get("duration") or 100
            ends.append(elapsed)
            if elapsed >= limit:
                break

    fps = fps or min(FASTEST, max(1, round(1000 * len(ends) / elapsed)))
    count = 1 if len(ends) == 1 else max(1, round(min(elapsed, limit) * fps / 1000))

    # Even the shortest image entry needs at least 21 bytes of the 16 KB description.
    if count > (16 * 1024) // 21:
        sys.exit("Too many frames. Try a lower --fps or fewer --seconds.")

    def frames():
        with open_image(path) as animation:
            index = 0
            for sample in range(count):
                while index + 1 < len(ends) and ends[index] * fps <= sample * 1000:
                    index += 1
                animation.seek(index)
                yield ImageOps.exif_transpose(animation).convert("RGBA")

    return frames(), count, fps


class Face:
    def __init__(self, name):
        if not isinstance(name, str) or len(name) > 32 or any(ord(c) < 32 or 127 <= ord(c) < 160 for c in name):
            sys.exit("A face name can have up to 32 characters and no control characters.")
        self.description = {"name": name, "images": [], "layers": []}
        self.offsets = {}
        self.data = bytearray()

    def add_image(self, content):
        images = self.description["images"]
        # A long GIF frame may occupy several ticks. Keep its place in the sequence each time,
        # but only store the encoded bytes once.
        if content not in self.offsets:
            if len(self.data) + len(content) > LARGEST_FACE:
                sys.exit("Images exceed 1280 KB. Try a lower --quality, --fps, --size or fewer --seconds.")
            self.offsets[content] = len(self.data)
            self.data.extend(content)
        images.append({"offset": self.offsets[content], "size": len(content)})
        return len(images) - 1

    def add_animation(self, images, fps, quality, **place):
        # All images are JPEGs, so transparent parts turn black.
        first = len(self.description["images"])
        for image in images:
            if max(image.size) > DISPLAY:
                sys.exit(f"Animation frames must fit within {DISPLAY} by {DISPLAY} pixels.")
            self.add_image(encode(fill_black(image), quality))
        count = len(self.description["images"]) - first
        self.add_layer({"type": "animation", "first": first, "count": count, "fps": fps, **place})

    def add_layer(self, layer):
        layers = self.description["layers"]
        if len(layers) >= 32:
            sys.exit("A face can have at most 32 layers.")
        if layer["type"] == "animation" and any(item["type"] == "animation" for item in layers):
            sys.exit("A face can have only one animation.")
        layers.append(layer)

    def build(self):
        text = json.dumps(self.description, ensure_ascii=False, separators=(",", ":")).encode()
        if len(text) > 16 * 1024:
            sys.exit("There are too many images. Try a lower --fps or fewer --seconds.")
        rest = struct.pack("<I", len(text)) + text + self.data
        return b"NBF1" + struct.pack("<II", 12 + len(rest), zlib.crc32(rest)) + rest


def fill_black(image):
    from PIL import Image

    image = image.convert("RGBA")
    return Image.alpha_composite(Image.new("RGBA", image.size, "black"), image)


def source_file(path, output):
    if not path.is_file():
        raise ValueError(f"Cannot read input file: {path}")
    if output.exists() and path.samefile(output):
        raise ValueError(f"Choose an output file different from the input: {path}")
    return path


def write(path, content, largest, hint):
    print(f"{path}: {len(content) / 1024:.0f} KB of {largest // 1024} KB")
    if len(content) > largest:
        sys.exit(f"This is too large, nothing was written. {hint}")
    # Write on the same filesystem. If conversion is interrupted or the disk fills
    # up, leave the previous output alone.
    path = path.resolve()
    if path.exists() and (not path.is_file() or not os.access(path, os.W_OK)):
        raise ValueError(f"Cannot replace output file: {path}")
    with tempfile.TemporaryDirectory(dir=path.parent) as folder:
        temporary = pathlib.Path(folder, "output")
        temporary.write_bytes(content)
        if path.exists():
            temporary.chmod(path.stat().st_mode & 0o777)
        temporary.replace(path)


def write_face(args, face):
    write(args.output, face.build(), LARGEST_FACE, "Try a lower --quality, --fps, --size or fewer --seconds.")


def make_picture(args):
    face = Face(args.name or args.input.stem[:32])
    frames, count, fps = read_animation(args.input, args.fps, args.seconds)
    images = (fill_square(image, args.size) for image in frames)
    if count == 1:
        face.add_layer({"type": "image", "image": face.add_image(encode(next(images), args.quality))})
    else:
        print(f"{count} images, {fps} per second")
        face.add_animation(images, fps, args.quality)
    for layer in CLOCKS[args.clock]:
        face.add_layer(layer)
    write_face(args, face)


def make_face(args):
    source = json.loads(args.input.read_text())
    folder = args.input.parent
    face = Face(args.name or source["name"])
    for layer in source["layers"]:
        if layer["type"] == "animation":
            layer = dict(layer)
            path = source_file(folder / layer.pop("file"), args.output)
            images, _, fps = read_animation(path, layer.pop("fps", None), args.seconds)
            layer.pop("type")
            face.add_animation(images, fps, args.quality, **layer)
        elif "image" in layer:
            with open_image(source_file(folder / layer["image"], args.output)) as image:
                face.add_layer({**layer, "image": face.add_image(encode(image, args.quality))})
        else:
            face.add_layer(layer)
    write_face(args, face)


def make_sound(args):
    command = ["ffmpeg", "-nostdin", "-v", "error", "-abort_on", "empty_output", "-i", str(args.input),
               "-map", "0:a:0", "-map_metadata", "-1"]
    if args.seconds:
        command += ["-t", str(args.seconds)]
    command += ["-ac", "1", "-ar", "16000", "-c:a", "adpcm_ima_wav", "-block_size", "256", "-bitexact"]
    # Stop work once the output cannot fit. The extra byte ensures that the size
    # check rejects a stopped conversion instead of saving a shortened sound.
    command += ["-fs", str(LARGEST_SOUND + 1)]
    # A file, because ffmpeg can only fill in the sizes if it can go back.
    with tempfile.TemporaryDirectory() as folder:
        result = pathlib.Path(folder, "sound.wav")
        subprocess.run([*command, "-f", "wav", str(result)], check=True)
        content = result.read_bytes()
    write(args.output, content, LARGEST_SOUND, "About 56 seconds fit, so try --seconds.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(required=True)
    for name, function in [("picture", make_picture), ("face", make_face), ("sound", make_sound)]:
        command = commands.add_parser(name)
        command.set_defaults(function=function)
        command.add_argument("input", type=pathlib.Path)
        command.add_argument("output", type=pathlib.Path)
        command.add_argument("--seconds", type=float, help="use only the beginning")
        if name != "sound":
            command.add_argument("--name", help="shown on the LAN page, up to 32 characters")
            command.add_argument("--quality", type=int, default=80, help="of JPEGs, 1 to 95")
        if name == "picture":
            command.add_argument("--fps", type=int, help="images per second, up to 15")
            command.add_argument("--size", type=int, default=DISPLAY, help="width and height in pixels")
            command.add_argument("--clock", choices=CLOCKS, default="none", help="what to draw above the picture")
    args = parser.parse_args()
    if args.seconds is not None and (not math.isfinite(args.seconds) or args.seconds <= 0):
        parser.error("--seconds must be a positive, finite number.")
    if not 1 <= getattr(args, "quality", 80) <= 95:
        parser.error("--quality must be between 1 and 95.")
    if not 1 <= getattr(args, "size", DISPLAY) <= DISPLAY:
        parser.error(f"--size must be between 1 and {DISPLAY}.")
    try:
        source_file(args.input, args.output)
        args.function(args)
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
