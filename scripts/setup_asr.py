"""One-time setup. Run with 64-bit Python on Windows, from any directory."""
import hashlib
import io
import urllib.request
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parents[1] / "build-asr"
root.mkdir(exist_ok=True)


def install(url, digest=None):
    print("Downloading", url, flush=True)
    with urllib.request.urlopen(url, timeout=90) as response:
        data = response.read()
    if digest and hashlib.sha256(data).hexdigest() != digest:
        raise RuntimeError("Package checksum mismatch")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        archive.extractall(root)


if not (root / "vosk/libvosk.dll").exists():
    install("https://files.pythonhosted.org/packages/c0/4c/deb0861f7da9696f8a255f1731bb73e9412cca29c4b3888a3fcb2a930a59/vosk-0.3.45-py3-none-win_amd64.whl",
            "6994ddc68556c7e5730c3b6f6bad13320e3519b13ce3ed2aa25a86724e7c10ac")
if not (root / "vosk-model-small-cn-0.22/am/final.mdl").exists():
    install("https://alphacephei.com/vosk/models/vosk-model-small-cn-0.22.zip")
print("Offline ASR ready:", root)
