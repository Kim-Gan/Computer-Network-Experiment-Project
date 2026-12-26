"""Install local SenseVoice for Windows x64. Run with py -3 scripts/setup_sense.py."""
import hashlib
import io
import json
from pathlib import Path
import shutil
import sys
import tarfile
import tempfile
import urllib.request
import zipfile

BASE = "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/"
ARCHIVE = "sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2025-09-09.tar.bz2"
PUNCT = "https://github.com/k2-fsa/sherpa-onnx/releases/download/punctuation-models/sherpa-onnx-punct-ct-transformer-zh-en-vocab272727-2024-04-12-int8.tar.bz2"
HASHES = {
    "punct.onnx": "65a3fb9f5ad7bfb96bf69e0dc4481df97f6ee60513c1d94ce981ba6effd524b1",
    "model.int8.onnx": "12ca1a2ae7ecf3e0019ef2822307ee0b5cadc9196569e379b4c4026f8205276d",
    "silero_vad.onnx": "9e2449e1087496d8d4caba907f23e0bd3f78d91fa552479bb9c23ac09cbb1fd6",
    "tokens.txt": "f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc",
}
root = Path(__file__).resolve().parents[1] / "build-asr" / "sense"


def verified_file(path, name):
    digest = hashlib.sha256()
    with path.open("rb") as fp:
        for chunk in iter(lambda: fp.read(1048576), b""):
            digest.update(chunk)
    return digest.hexdigest() == HASHES[name]


def save(source, name):
    with tempfile.NamedTemporaryFile(dir=root, delete=False) as out:
        temp = Path(out.name)
    try:
        with temp.open("wb") as out:
            shutil.copyfileobj(source, out)
        if not verified_file(temp, name):
            raise ValueError("Checksum mismatch: " + name)
        temp.replace(root / name)
    finally:
        temp.unlink(missing_ok=True)


def install():
    root.mkdir(parents=True, exist_ok=True)
    tag = f"cp{sys.version_info.major}{sys.version_info.minor}"
    for name in ("sherpa-onnx-core", "sherpa-onnx"):
        with urllib.request.urlopen(f"https://pypi.org/pypi/{name}/2.0.4/json", timeout=60) as response:
            files = json.load(response)["urls"]
        wheel = next(f for f in files if f["filename"].endswith("win_amd64.whl")
                     and ("-py3-" in f["filename"] or f"-{tag}-" in f["filename"]))
        with urllib.request.urlopen(wheel["url"], timeout=90) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != wheel["digests"]["sha256"]:
            raise ValueError("Checksum mismatch: " + name)
        zipfile.ZipFile(io.BytesIO(data)).extractall(root)
    missing = {name for name in HASHES if not (root/name).exists() or not verified_file(root/name, name)}
    if "punct.onnx" in missing:
        print("Downloading CT-Transformer INT8...", flush=True)
        with urllib.request.urlopen(PUNCT, timeout=120) as response, tarfile.open(fileobj=response, mode="r|bz2") as archive:
            for member in archive:
                if member.isfile() and Path(member.name).name == "model.int8.onnx":
                    save(archive.extractfile(member), "punct.onnx")
                    missing.remove("punct.onnx")
                    break
        if "punct.onnx" in missing:
            raise RuntimeError("Missing punctuation model")
    if "silero_vad.onnx" in missing:
        with urllib.request.urlopen(BASE+"silero_vad.onnx", timeout=90) as response:
            save(response, "silero_vad.onnx")
        missing.remove("silero_vad.onnx")
    if missing:
        print("Downloading SenseVoice INT8...", flush=True)
        with urllib.request.urlopen(BASE+ARCHIVE, timeout=120) as response, tarfile.open(fileobj=response, mode="r|bz2") as archive:
            for member in archive:
                name = Path(member.name).name
                if member.isfile() and name in missing:
                    save(archive.extractfile(member), name)
                    missing.remove(name)
    if missing:
        raise RuntimeError("Missing files: " + str(missing))
    print("SenseVoice ready:", root)


if __name__ == "__main__":
    install()
