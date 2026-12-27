"""Integration checks with a local Mandarin speech sample, no SIP server needed."""
from pathlib import Path
import subprocess
import sys
import wave
import json
import hashlib
import tempfile
import uuid
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / "scripts/transcribe.py"


class TranscriptionTest(unittest.TestCase):
    def setUp(self):
        self.folder = Path(tempfile.gettempdir()) / ("lablink-" + uuid.uuid4().hex)
        self.folder.mkdir()
        self.addCleanup(self.folder.rmdir)
        for name in ("local.wav", "remote.wav", "transcript.txt", "speech-spans.json"):
            self.addCleanup((self.folder / name).unlink, missing_ok=True)
        self.output = self.folder / "transcript.txt"

    def track(self, name, samples):
        with wave.open(str(self.folder / (name + ".wav")), "wb") as f:
            f.setparams((1, 2, 16000, 0, "NONE", ""))
            f.writeframes(samples)

    def execute(self, ok):
        run = subprocess.run([sys.executable, "-I", str(SCRIPT), str(self.folder)],
                             capture_output=True, timeout=60)
        self.assertEqual(run.returncode == 0, ok, run.stderr.decode("utf8", "replace"))

    def test_bad_input_preserves_text(self):
        self.output.write_text("previous", encoding="utf8")
        self.track("local", bytes(32000))
        self.execute(False)
        self.track("remote", b"")
        self.execute(False)
        self.track("remote", bytes(32000))
        self.execute(False)
        self.assertEqual(self.output.read_text(encoding="utf8"), "previous")

    def test_speakers_and_timing(self):
        sample = SCRIPT.parents[1] / "build-asr/sample.wav"
        if not sample.exists():
            self.skipTest("Place a short Mandarin 16 kHz mono PCM16 WAV in build-asr/sample.wav")
        with wave.open(str(sample)) as f:
            speech = f.readframes(f.getnframes())
        delay = bytes(3 * 32000)
        self.track("remote", speech + delay)
        self.track("local", delay + speech)
        self.execute(True)
        timing = json.loads((self.folder / "speech-spans.json").read_text(encoding="utf8"))
        self.assertEqual(timing["transcriptHash"], hashlib.sha256(self.output.read_bytes()).hexdigest())
        for who in ("我", "对方"):
            start, end = timing["spans"][who][0]
            self.assertGreater(end, start)
        first = self.output.read_text(encoding="utf8")
        self.assertLess(first.index("对方："), first.index("我："))
        stamps = [float(next(line for line in first.splitlines() if who in line)[4:10])
                  for who in ("我：", "对方：")]
        self.assertAlmostEqual(stamps[0]-stamps[1], 3, delta=0.15)
        self.execute(True)
        self.assertEqual(first, self.output.read_text(encoding="utf8"))


if __name__ == "__main__":
    unittest.main()
