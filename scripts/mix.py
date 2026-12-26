"""Mix LabLink PCM16 WAVs on the same timeline, in bounded blocks."""
from array import array
import os
from pathlib import Path
import sys
import tempfile
import wave


def mix(folder):
    paths = [folder / name for name in ("local.wav", "remote.wav")]
    output = folder / "mixed.wav"
    with wave.open(str(paths[0])) as a, wave.open(str(paths[1])) as b:
        rate = a.getframerate()
        if not all(s.getnchannels() == 1 and s.getsampwidth() == 2 and
                   s.getframerate() == rate and s.getnframes() > 0 for s in (a,b)):
            raise ValueError("需要两份采样率一致的非空单声道 PCM16 录音")
        count = max(a.getnframes(), b.getnframes())
        if output.is_file() and output.stat().st_mtime_ns >= max(p.stat().st_mtime_ns for p in paths):
            if output.stat().st_size == 44 + count * 2:
                return
        with tempfile.NamedTemporaryFile(dir=folder, delete=False) as tmp:
            name = Path(tmp.name)
        try:
            with wave.open(str(name), "wb") as dest:
                dest.setparams((1, 2, rate, count, "NONE", ""))
                for offset in range(0, count, 16384):
                    n = min(16384, count - offset)
                    tracks = []
                    for source in (a,b):
                        data = source.readframes(n)
                        if len(data) != 2 * max(0, min(n, source.getnframes()-offset)):
                            raise ValueError("录音文件不完整")
                        tracks.append(array("h", data.ljust(n * 2, b"\0")))
                    # Windows is little endian. Average samples to avoid clipping.
                    block = array("h", ((x+y)//2 for x,y in zip(*tracks)))
                    dest.writeframesraw(block.tobytes())
            os.replace(name, output)
        finally:
            name.unlink(missing_ok=True)


if __name__ == "__main__":
    if sys.stderr is not None:
        sys.stderr.reconfigure(encoding="utf8")
    try:
        mix(Path(sys.argv[1]))
    except Exception as exc:
        sys.exit(str(exc) or "无法读取录音")
