"""Check the shared timeline, overlap, unequal endings and cache."""
from pathlib import Path
import runpy
import struct
import uuid
import wave

root = Path(__file__).resolve().parents[1]
mix = runpy.run_path(str(root / "scripts/mix.py"))["mix"]

directory = root / uuid.uuid4().hex
directory.mkdir()
try:

    output = directory / "mixed.wav"
    for name, samples in (("local", [2000, 0, 32000]), ("remote", [0, -8000, 32000]+[0]*16384+[600])):
        with wave.open(str(directory / (name + ".wav")), "wb") as f:
            f.setparams((1, 2, 16000, 0, "NONE", ""))
            f.writeframes(struct.pack("<%dh" % len(samples), *samples))
        if name == "local":
            try:
                mix(directory)
            except FileNotFoundError:
                assert not output.exists()
            else:
                raise AssertionError("single track accepted")
    mix(directory)
    with wave.open(str(output)) as f:
        assert f.getnframes() == 16388
        assert f.readframes(3) == struct.pack("<hhh", 1000, -4000, 32000)
        f.setpos(16387)
        assert f.readframes(1) == struct.pack("<h", 300)
    stamp = output.stat().st_mtime_ns
    mix(directory)
    assert output.stat().st_mtime_ns == stamp
finally:
    for name in ("local.wav","remote.wav","mixed.wav"):
        (directory / name).unlink(missing_ok=True)
    directory.rmdir()
print("Mix OK")

