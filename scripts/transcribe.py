"""Offline, two-track Mandarin transcription. Python 3.9+, Windows x64."""
import ctypes as c
import json
import os
from pathlib import Path
import sys
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[1] / "build-asr"
MODEL = ROOT / "vosk-model-small-cn-0.22"


def engine():
    dll = ROOT / "vosk" / "libvosk.dll"
    if not dll.exists() or not MODEL.is_dir():
        raise RuntimeError("缺少 Vosk 运行库或中文模型，请运行 scripts/setup_asr.py")
    lib = c.CDLL(str(dll))
    ptr, string = c.c_void_p, c.c_char_p
    for name, result, args in [
        ("model_new", ptr, [string]), ("model_free", None, [ptr]),
        ("recognizer_new", ptr, [ptr, c.c_float]), ("recognizer_free", None, [ptr]),
        ("recognizer_set_words", None, [ptr, c.c_int]),
        ("recognizer_accept_waveform", c.c_int, [ptr, string, c.c_int]),
        ("recognizer_result", string, [ptr]), ("recognizer_final_result", string, [ptr]),
        ("set_log_level", None, [c.c_int]),
    ]:
        fn = getattr(lib, "vosk_" + name)
        fn.argtypes, fn.restype = args, result
    lib.vosk_set_log_level(-1)
    return lib


def read_track(lib, model, path, speaker):
    with wave.open(str(path), "rb") as audio:
        if (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) != (1, 2, 16000):
            raise ValueError(f"{path.name} 需要 16 kHz 单声道 16 位 PCM")
        if not audio.getnframes():
            raise ValueError(f"{path.name} 为空，请先停止录音")
        rec = lib.vosk_recognizer_new(model, 16000)
        if not rec:
            raise RuntimeError("无法创建识别器")
        try:
            lib.vosk_recognizer_set_words(rec, 1)
            while True:
                block = audio.readframes(4000)
                if block:
                    status = lib.vosk_recognizer_accept_waveform(rec, block, len(block))
                    if status < 0:
                        raise RuntimeError("音频识别失败")
                    if not status:
                        continue
                    raw = lib.vosk_recognizer_result(rec)
                else:
                    if audio.tell() != audio.getnframes():
                        raise ValueError(f"{path.name} 文件不完整")
                    raw = lib.vosk_recognizer_final_result(rec)
                words = json.loads(raw).get("result", [])
                if words:
                    yield (round(words[0]["start"] * 1000), speaker,
                           "".join(w["word"] for w in words))
                if not block:
                    break
        finally:
            lib.vosk_recognizer_free(rec)


def transcribe(folder):
    paths = [(folder / "local.wav", "我"), (folder / "remote.wav", "对方")]
    if not all(path.is_file() for path, _ in paths):
        raise ValueError("请选择同时包含 local.wav 和 remote.wav 的录音目录")
    lib = engine()
    model = lib.vosk_model_new(str(MODEL).encode())
    if not model:
        raise RuntimeError("中文模型加载失败，请检查模型文件")
    try:
        rows = [row for path, speaker in paths for row in read_track(lib, model, path, speaker)]
    finally:
        lib.vosk_model_free(model)
    if not rows:
        raise ValueError("没有识别到语音，请检查录音是否有声")
    lines = []
    for ms, speaker, text in sorted(rows, key=lambda row: row[0]):
        minutes, rest = divmod(ms, 60000)
        lines.append(f"[{minutes:02}:{rest//1000:02}.{rest%1000:03}] {speaker}：{text}")
    output = folder / "transcript.txt"
    with tempfile.NamedTemporaryFile(dir=folder, delete=False, mode="w", encoding="utf-8") as f:
        temp = Path(f.name)
        f.write("\n".join(lines) + "\n")
    try:
        os.replace(temp, output)
    finally:
        temp.unlink(missing_ok=True)
    return output


if __name__ == "__main__":
    sys.stderr.reconfigure(encoding="utf-8")
    try:
        transcribe(Path(sys.argv[1]))
    except Exception as error:
        print(str(error) or "录音格式错误", file=sys.stderr)
        sys.exit(1)
