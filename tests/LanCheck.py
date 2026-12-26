"""Run the Qt client against a loopback service with disposable audio copies."""
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import threading
import uuid

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("lan_ai", root/"scripts/lan_ai.py")
api = importlib.util.module_from_spec(spec)
spec.loader.exec_module(api)
folder = root/"build-asr"/uuid.uuid4().hex
folder.mkdir()
try:
    os.environ["LOCALAPPDATA"] = str(folder)
    for name in ("local.wav", "remote.wav"):
        shutil.copyfile(root/"build-asr"/name, folder/name)
    with api.make_server("127.0.0.1") as server:
        assert not server.verify_request(None, ("192.168.56.33", 1234))
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            result = subprocess.run([sys.argv[1], str(folder), *sys.argv[2:]],
                                    input=(server.code+"\n").encode(), timeout=240)
            print("LAN check:",result.returncode)
            assert result.returncode == 0
            assert not list(server.work.iterdir())
        finally:
            server.shutdown()
            thread.join()
finally:
    shutil.rmtree(folder)
