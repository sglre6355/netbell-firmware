"""Exercise the PC checker and the face generator together."""

import json
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import wave

root = pathlib.Path(__file__).resolve().parents[2]
checker = sys.argv[1]


def check(*paths, expected=0):
    result = subprocess.run([checker, *paths], capture_output=True, text=True)
    if result.returncode != expected:
        raise RuntimeError(f"{result.returncode}: {result.stdout} {result.stderr}")
    return result.stdout


def adpcm(size):
    fmt = struct.pack("<HHIIHHHH", 17, 1, 16000, 8110, 256, 4, 2, 505)
    body = b"WAVEfmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", size) + bytes(size)
    return b"RIFF" + struct.pack("<I", len(body)) + body


with tempfile.TemporaryDirectory() as folder:
    face = pathlib.Path(folder, "digital.face")
    wav = pathlib.Path(folder, "sound.wav")
    subprocess.run([sys.executable, root / "tools/make_file.py", "face", root / "faces/digital.json", face], check=True)
    wav.write_bytes(adpcm(256))
    report = check(face, wav)
    assert "デジタル" in report and "16000 Hz" in report
    face.write_bytes(face.read_bytes()[:-1])
    assert "16000 Hz" in check(face, wav, expected=1)
    wav.write_bytes(adpcm(448 * 1024))
    check(wav, expected=1)
    check(pathlib.Path(folder, "missing"), expected=1)
    check(expected=2)


def convert(kind, source, destination, *options, valid=True):
    result = subprocess.run([sys.executable, root / "tools/make_file.py", kind, source, destination, *options],
                            text=True, capture_output=True)
    if valid:
        assert result.returncode == 0, result.stderr
        check(destination)
    else:
        assert result.returncode != 0 and "Traceback" not in result.stderr, result.stderr


with tempfile.TemporaryDirectory() as folder:
    source = pathlib.Path(folder, "original.json")
    source.write_text('{"name":"clock","layers":[]}')
    original = source.read_bytes()
    convert("face", source, source, valid=False)
    assert source.read_bytes() == original
    face = pathlib.Path(folder, "test.face")
    face.write_bytes(b"keep")
    for option, value in [("--quality", "0"), ("--seconds", "nan"), ("--name", "x" * 33)]:
        convert("face", source, face, option, value, valid=False)
        assert face.read_bytes() == b"keep"
    backup = pathlib.Path(folder, "previous.face")
    backup.hardlink_to(face)
    convert("face", source, face)
    assert backup.read_bytes() == b"keep"

    try:
        from PIL import Image
    except ImportError:
        print("Skipping picture conversion: Pillow is not installed")
    else:
        gif = pathlib.Path(folder, "frames.gif")
        frames = [Image.new("RGB", (40, 20), color) for color in ["red", "green", "blue"]]
        frames[0].save(gif, save_all=True, append_images=frames[1:], duration=[200, 100, 300])
        convert("picture", gif, face, "--fps", "10", "--seconds", "0.4", "--size", "24")
        assert "4 images" in check(face)
        data = face.read_bytes()
        length, = struct.unpack_from("<I", data, 12)
        images = json.loads(data[16:16 + length])["images"]
        assert images[0] == images[1] and images[1] != images[2]
        convert("picture", gif, face, "--seconds", "0.1")
        assert "1 images" in check(face)
        convert("picture", gif, face, "--fps", "16", valid=False)
        convert("picture", gif, face, "--size", "481", valid=False)
        source.write_text('{"name":"clock","layers":[{"type":"animation","file":"frames.gif"}]}')
        convert("face", source, face)
        assert "3 images" in check(face)
        original = gif.read_bytes()
        convert("face", source, gif, valid=False)
        assert gif.read_bytes() == original
        photo = pathlib.Path(folder, "photo.png")
        frames[0].save(photo)
        source.write_text('{"name":"clock","layers":[{"type":"image","image":"photo.png"}]}')
        alias = pathlib.Path(folder, "photo-backup.png")
        alias.hardlink_to(photo)
        original = photo.read_bytes()
        convert("face", source, alias, valid=False)
        assert photo.read_bytes() == alias.read_bytes() == original

    if shutil.which("ffmpeg"):
        raw = pathlib.Path(folder, "silence.wav")
        with wave.open(str(raw), "wb") as output:
            output.setparams((2, 2, 44100, 0, "NONE", ""))
            output.writeframes(bytes(44100 * 4))
        destination = pathlib.Path(folder, "converted.wav")
        convert("sound", raw, destination, "--seconds", "0.2")
        before = destination.read_bytes()
        for duration in [0, 120]:
            with wave.open(str(raw), "wb") as output:
                output.setparams((1, 2, 16000, 0, "NONE", ""))
                output.writeframes(bytes(16000 * duration * 2))
            convert("sound", raw, destination, valid=False)
            assert destination.read_bytes() == before
        convert("sound", raw, destination, "--seconds", "1")
