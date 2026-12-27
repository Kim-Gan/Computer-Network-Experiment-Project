"""Run after building SipAccountTest. No real credentials or FreeSWITCH needed."""
import socket
import subprocess
import sys
import time
from pathlib import Path

exe = Path(__file__).resolve().parents[1] / "build-client-video/Debug/SipAccountTest.exe"
if len(sys.argv) > 1:
    exe = Path(sys.argv[1]).resolve()
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
    server.bind(("127.0.0.1", 5060))
    server.settimeout(0.25)
    child = subprocess.Popen([str(exe), "--recovery"], stdin=subprocess.PIPE)
    start = time.monotonic()
    child.stdin.write(b"127.0.0.1\n1001\nlocal-test\n")
    child.stdin.close()
    probes = set()
    registered = []
    online = set()
    withdrawn = False
    delayed = []
    try:
        while child.poll() is None and time.monotonic()-start < 65:
            try:
                data, src = server.recvfrom(65535)
            except socket.timeout:
                continue
            lines = data.decode().split("\r\n")
            h = dict(x.split(": ", 1) for x in lines[1:] if ": " in x)
            status = "200 OK"
            extra = ""
            if lines[0].startswith("PUBLISH "):
                drop = False
                if h.get("Expires") == "0":
                    withdrawn = True
                else:
                    assert "<basic>open</basic>" in data.decode(), lines
                    online.add(len(registered))
                    extra = "SIP-ETag: lab\r\nExpires: 300\r\n"
                print("PUBLISH", len(registered), h.get("Expires"), flush=True)
            elif lines[0].startswith("OPTIONS "):
                probes.add(h["Call-ID"])
                drop = len(probes) > 3 and len(registered) < 2
            elif lines[0].startswith("REGISTER "):
                drop = False
                elapsed = round(time.monotonic()-start, 1)
                registered.append(elapsed)
                print(elapsed, lines[0], h.get("Expires"), flush=True)
                if len(registered) == 2:
                    status = "503 Service Unavailable"
                extra = "Contact: " + h["Contact"] + "\r\nExpires: "+h.get("Expires","300")+"\r\n"
            else:
                continue
            headers = "".join(k+": "+h[k]+"\r\n" for k in ("Via","From","Call-ID","CSeq"))
            response = "SIP/2.0 "+status+"\r\n"+headers+"To: "+h["To"]+";tag=lab\r\n"+extra+"Content-Length: 0\r\n\r\n"
            if drop:
                delayed.append((response.encode(),src))
                continue
            server.sendto(response.encode(),src)
            # Deliver old probe responses after the rejected registration.
            while delayed:
                server.sendto(*delayed.pop())
        assert child.poll() == 0 and len(registered) == 4, registered
        assert {1, 3} <= online and withdrawn, (online, withdrawn)
        assert registered[1] >= 34 and registered[2]-registered[1] >= 4.9, registered
        print("Recovery and logout OK")
    finally:
        if child.poll() is None:
            child.kill()
            child.wait()
