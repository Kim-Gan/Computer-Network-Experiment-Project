"""Offline, two-track Mandarin transcription. Python 3.9+, Windows x64."""
import ctypes as c
import json
import hashlib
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
        raise RuntimeError("缺少 Vosk 运行库或中文模型，请运行 py -3 scripts/setup_sense.py 或恢复原 Vosk 环境")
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


def read_track(lib, model, path, speaker, spans):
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
                    spans[speaker].append([round(words[0]["start"]*1000), round(words[-1]["end"]*1000)])
                    yield (round(words[0]["start"] * 1000), speaker,
                           "".join(w["word"] for w in words))
                if not block:
                    break
        finally:
            lib.vosk_recognizer_free(rec)


def punctuated_rows(ms, speaker, text, tokens, punct):
    """Insert only punctuation, retaining original digits, spacing and words."""
    marked = punct.add_punctuation(text)
    suffix = {}
    pos = 0
    for char in marked:
        if char.isspace():
            continue
        while pos < len(text) and text[pos].isspace():
            pos += 1
        if pos < len(text) and char == text[pos]:
            pos += 1
        elif char in "，。？！、；：" and pos:
            suffix[pos] = char
        else:
            # Some model versions normalize names or numbers. Never rewrite them.
            suffix = {}
            break
    if text[pos:].strip():
        suffix.clear()
    if text[-1] not in "。？！.!?" and len(text) not in suffix:
        suffix[len(text)] = "。"

    # Only split at known token boundaries. Never invent a timestamp.
    offsets = {}
    cursor = 0
    for token, stamp in tokens:
        word = token.replace("▁", "").strip()
        if not word:
            continue
        while cursor < len(text) and text[cursor].isspace():
            cursor += 1
        if not text.startswith(word, cursor):
            break
        offsets[cursor] = stamp
        cursor += len(word)

    start, at, buf = 0, ms, ""
    for i, char in enumerate(text, 1):
        mark = suffix.get(i, "")
        buf += char + mark
        if i == len(text):
            break
        if mark in ("。", "？", "！", "；") or (mark and i-start >= 26) or i-start >= 48:
            nxt = i
            while nxt < len(text) and text[nxt].isspace():
                nxt += 1
            if nxt in offsets and offsets[nxt] > at:
                yield at, speaker, buf.strip()
                start, at, buf = nxt, offsets[nxt], ""
    if buf.strip():
        yield at, speaker, buf.strip()




def sense_rows(paths, spans):
    from array import array
    base = ROOT / "sense"
    sys.path.insert(0, str(base))
    import sherpa_onnx as sherpa
    engine = sherpa.OfflineRecognizer.from_sense_voice(
        model=str(base / "model.int8.onnx"), tokens=str(base / "tokens.txt"),
        language="zh", use_itn=True, num_threads=4)
    punct = None
    if (base / "punct.onnx").is_file():
        punct = sherpa.OfflinePunctuation(sherpa.OfflinePunctuationConfig(
            model=sherpa.OfflinePunctuationModelConfig(
                ct_transformer=str(base / "punct.onnx"), num_threads=2)))
    cfg = sherpa.VadModelConfig()
    cfg.silero_vad.model = str(base / "silero_vad.onnx")
    cfg.silero_vad.min_silence_duration = 0.55
    cfg.silero_vad.max_speech_duration = 16
    cfg.sample_rate = 16000
    for path, speaker in paths:
        # Keep nearby phrases together so a short pause need not end a sentence.
        pending, tokens, start, end = "", [], 0, 0
        vad = sherpa.VoiceActivityDetector(cfg, buffer_size_in_seconds=40)
        with wave.open(str(path), "rb") as audio:
            if (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) != (1,2,16000) or not audio.getnframes():
                raise ValueError(f"{path.name} 需要非空 16 kHz 单声道 16 位 PCM")
            while True:
                block = audio.readframes(512)
                if block:
                    vad.accept_waveform([v/32768 for v in array("h",block.ljust(1024,b"\0"))])
                else:
                    if audio.tell()!=audio.getnframes():
                        raise ValueError("录音不完整")
                    vad.flush()
                while not vad.empty():
                    segment = vad.front
                    stream = engine.create_stream()
                    stream.accept_waveform(16000, segment.samples)
                    engine.decode_stream(stream)
                    text = stream.result.text.strip()
                    if text:
                        ms = round(segment.start / 16)
                        # Punctuation can merge two phrases. Keep their silent gap.
                        stop = round(min(audio.getnframes(), segment.start + len(segment.samples)) / 16)
                        spans[speaker].append([ms, stop])
                        if punct is None:
                            yield ms, speaker, text
                        else:
                            if pending and (ms - end > 1400 or len(pending) + len(text) > 220):
                                yield from punctuated_rows(start, speaker, pending, tokens, punct)
                                pending, tokens = "", []
                            if not pending:
                                start = ms
                            pending += text
                            end = stop
                            tokens.extend((t, ms + round(ts * 1000)) for t, ts in
                                          zip(stream.result.tokens, stream.result.timestamps))
                    vad.pop()
                if not block:
                    break
        if pending:
            yield from punctuated_rows(start, speaker, pending, tokens, punct)


def vosk_rows(paths, spans):
    lib = engine()
    model = lib.vosk_model_new(str(MODEL).encode())
    if not model:
        raise RuntimeError("中文模型加载失败，请检查模型文件")
    try:
        rows = [row for path, speaker in paths for row in read_track(lib, model, path, speaker, spans)]
    finally:
        lib.vosk_model_free(model)
    return rows


def transcribe(folder):
    paths = [(folder / "local.wav", "我"), (folder / "remote.wav", "对方")]
    if not all(path.is_file() for path, _ in paths):
        raise ValueError("请选择同时包含 local.wav 和 remote.wav 的录音目录")
    spans = {"我": [], "对方": []}
    if (ROOT / "sense" / "model.int8.onnx").exists():
        rows = list(sense_rows(paths, spans))
    else:
        rows = vosk_rows(paths, spans)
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
    # Bind timings to the exact bytes on disk, including platform line endings.
    timing = {"transcriptHash": hashlib.sha256(output.read_bytes()).hexdigest(), "spans": spans}
    with tempfile.NamedTemporaryFile(dir=folder, delete=False, mode="w", encoding="utf-8") as f:
        temp = Path(f.name)
        json.dump(timing, f, ensure_ascii=False)
    try:
        os.replace(temp, folder / "speech-spans.json")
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
