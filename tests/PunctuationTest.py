"""Offline punctuation regression tests, no model or recording required."""
from pathlib import Path
import runpy
import unittest
from unittest.mock import Mock

split = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts/transcribe.py"))["punctuated_rows"]


class PunctuationTest(unittest.TestCase):
    def rows(self, text, marked):
        model = Mock()
        model.add_punctuation.return_value = marked
        tokens = [(char, 1000 + i * 100) for i, char in enumerate(text)]
        return list(split(1000, "我", text, tokens, model))

    def test_sentence_timing(self):
        self.assertEqual(self.rows("几点开会明天上午九点", "几点开会？明天上午九点。"),
                         [(1000, "我", "几点开会？"), (1400, "我", "明天上午九点。")])

    def test_keep_numbers(self):
        self.assertEqual(self.rows("版本3.14", "版本3 . 14。")[0][2], "版本3.14。")
        self.assertEqual(self.rows("明天", "今天。")[0][2], "明天。")

    def test_long_text(self):
        text = "今天讨论项目进度" * 10
        rows = self.rows(text, text)
        self.assertGreater(len(rows), 1)
        self.assertEqual("".join(row[2] for row in rows), text + "。")


if __name__ == "__main__":
    unittest.main()
