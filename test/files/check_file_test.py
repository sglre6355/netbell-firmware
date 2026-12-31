"""Exercise the PC checker and the face generator together."""

import pathlib
import struct
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[2]
checker = sys.argv[1]


def check(*paths, expected=0):
    result = subprocess.run([checker, *paths], capture_output=True, text=True)
    if result.returncode != expected:
        raise RuntimeError(f"{result.returncode}: {result.stdout} {result.stderr}")
    return result.stdout


def wave(size):
    fmt = struct.pack("<HHIIHHHH", 17, 1, 16000, 8110, 256, 4, 2, 505)
    body = b"WAVEfmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", size) + bytes(size)
    return b"RIFF" + struct.pack("<I", len(body)) + body


with tempfile.TemporaryDirectory() as folder:
    face = pathlib.Path(folder, "digital.face")
    wav = pathlib.Path(folder, "sound.wav")
    subprocess.run([sys.executable, root / "tools/make_file.py", "face", root / "faces/digital.json", face], check=True)
    wav.write_bytes(wave(256))
    report = check(face, wav)
    assert "デジタル" in report and "16000 Hz" in report
    face.write_bytes(face.read_bytes()[:-1])
    assert "16000 Hz" in check(face, wav, expected=1)
    wav.write_bytes(wave(448 * 1024))
    check(wav, expected=1)
    check(pathlib.Path(folder, "missing"), expected=1)
    check(expected=2)
