import importlib.util
from pathlib import Path
import json
import tempfile
import unittest
import uuid

spec = importlib.util.spec_from_file_location("summarize", Path(__file__).resolve().parents[1]/"scripts/summarize.py")
app = importlib.util.module_from_spec(spec)
spec.loader.exec_module(app)


class SummaryTest(unittest.TestCase):
    def test_evidence_and_failure(self):
        folder = Path(tempfile.gettempdir()) / uuid.uuid4().hex
        folder.mkdir()
        self.addCleanup(folder.rmdir)
        source, output = folder/"transcript.txt", folder/"summary.json"
        self.addCleanup(source.unlink, missing_ok=True)
        self.addCleanup(output.unlink, missing_ok=True)
        line = "[00:05.100] 对方：我明天交报告"
        source.write_text("[00:01.000] 我：什么时候交报告\n"+line,encoding="utf8")
        def example(_):
            return dict(summary="讨论报告",decisions=[],todos=[
                dict(task="交报告",owner="对方",due="明天",source=2)])
        app.generate(folder, example)
        previous = output.read_bytes()
        info = json.loads(previous)
        self.assertEqual(info["todos"][0]["evidence"],line)
        self.assertEqual(info["transcriptHash"],app.digest(source.read_bytes()))
        def bad(lines):
            notes = example(lines)
            notes["todos"][0]["source"] = 9
            return notes
        with self.assertRaises(ValueError):
            app.generate(folder,bad)
        self.assertEqual(previous,output.read_bytes())

    def test_empty_actions(self):
        self.assertEqual(app.validate(dict(summary="闲聊",decisions=[],todos=[]),[])["todos"],[])


if __name__ == "__main__":
    unittest.main()
