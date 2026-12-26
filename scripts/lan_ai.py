"""LabLink single-host HTTPS service. No cloud or public listener."""
import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import os
from pathlib import Path
import secrets
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

ROOT = Path(__file__).resolve().parent
MAX = 128 * 1024 * 1024
LOCK = threading.Lock()


def process(kind, data, folder):
    if kind == "transcribe":
        n = int.from_bytes(data[:4], "big")
        if n < 44 or len(data)-4-n < 44:
            raise ValueError("bad audio")
        for name, raw in [("local", data[4:4+n]), ("remote", data[4+n:])]:
            if raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
                raise ValueError("bad WAV")
            (folder / (name+".wav")).write_bytes(raw)
        output = "transcript.txt"
    else:
        (folder/"transcript.txt").write_bytes(data)
        output = "summary.json"
    run = subprocess.run([sys.executable, "-I", str(ROOT/(kind+".py")), str(folder)],
                         timeout=540, capture_output=True)
    if run.returncode:
        raise RuntimeError("model error")
    return (folder/output).read_bytes()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def setup(self):
        self.request.settimeout(30)
        self.request.do_handshake()
        super().setup()

    def reply(self, code, data=b""):
        self.send_response(code)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        if not secrets.compare_digest(self.headers.get("Authorization","").encode(),
                                      b"Bearer " + self.server.token.encode()):
            return self.reply(403)
        if self.path == "/health":
            return self.reply(200, b"LabLink")
        if self.path not in ("/transcribe", "/summarize"):
            return self.reply(404)
        try:
            size = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            return self.reply(400)
        if not 0 < size <= (MAX if self.path == "/transcribe" else 256*1024):
            return self.reply(413)
        if not LOCK.acquire(False):
            return self.reply(429)
        try:
            data = self.rfile.read(size)
            if len(data) != size:
                return self.reply(400)
            folder = self.server.work / secrets.token_hex(16)
            folder.mkdir()
            try:
                result = process(self.path[1:], data, folder)
            finally:
                shutil.rmtree(folder)
        except ValueError:
            return self.reply(400)
        except Exception as exc:
            print("Request failed:", type(exc).__name__, flush=True)
            return self.reply(500)
        finally:
            LOCK.release()
        self.reply(200, result)


def private(ip):
    return any(ipaddress.IPv4Address(ip) in ipaddress.ip_network(n)
               for n in ("10.0.0.0/8","172.16.0.0/12","192.168.0.0/16","127.0.0.1/32"))


class RestrictedServer(ThreadingHTTPServer):
    daemon_threads = False

    def verify_request(self, request, client_address):
        return client_address[0] in self.allowed

    def handle_error(self, request, client_address):
        if not isinstance(sys.exc_info()[1], (ssl.SSLError, ConnectionError, TimeoutError)):
            super().handle_error(request, client_address)


def make_server(ip, port=18443, peer=None):
    if not private(ip):
        raise ValueError("Use a private LAN IPv4 address")
    if peer is not None and not private(peer):
        raise ValueError("Use a private peer IPv4 address")
    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, "LabLink")])
    now = datetime.datetime.now(datetime.timezone.utc)
    cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name)
            .public_key(key.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(now-datetime.timedelta(minutes=5))
            .not_valid_after(now+datetime.timedelta(days=1))
            .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address(ip))]), False)
            .sign(key, hashes.SHA256()))
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    work = Path(os.environ["LOCALAPPDATA"])/"LabLink"/"AI-Temp"
    work.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=work,delete=False) as f:
        path = Path(f.name)
        f.write(cert.public_bytes(serialization.Encoding.PEM))
        f.write(key.private_bytes(serialization.Encoding.PEM,serialization.PrivateFormat.PKCS8,
                                  serialization.NoEncryption()))
    try:
        ctx.load_cert_chain(path)
    finally:
        path.unlink(missing_ok=True)
    server = RestrictedServer((ip,port),Handler)
    server.allowed = {ip, peer}
    server.socket = ctx.wrap_socket(server.socket,server_side=True,do_handshake_on_connect=False)
    server.token = secrets.token_hex(20)
    server.work = work
    server.code = f"{ip}:{server.server_port}:{cert.fingerprint(hashes.SHA256()).hex()}:{server.token}"
    return server


if __name__ == "__main__":
    print("Available addresses:", *[ip for ip in socket.gethostbyname_ex(socket.gethostname())[2] if private(ip)])
    ip = input("Your Windows LAN IPv4 (127.0.0.1 for local test): ").strip()
    peer = None if ip == "127.0.0.1" else input("Teammate Windows LAN IPv4: ").strip()
    with make_server(ip, peer=peer) as server:
        print("Private pairing code (share only with your teammate):", server.code, sep="\n",flush=True)
        print("Keep open. Ctrl+C to stop. Finish requests before closing.")
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
