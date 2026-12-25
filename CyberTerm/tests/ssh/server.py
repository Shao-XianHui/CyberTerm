"""Local integration fixture. No outbound connections, accounts or system SSH daemon."""
import base64
import hashlib
import socket
import subprocess
import threading
import time
from importlib.metadata import PackageNotFoundError, version
from pathlib import Path

try:
    paramiko_version = version("paramiko")
except PackageNotFoundError:
    paramiko_version = "0.0"
if not (3, 5) <= tuple(map(int, paramiko_version.split(".")[:2])) < (5, 0):
    raise SystemExit(r"SshTest requires Paramiko >=3.5,<5. Run .\cyberterm.ps1 Init without -BuildOnly, then retry SshTest.")

import paramiko


class Server(paramiko.ServerInterface):
    def __init__(self, case):
        self.case = case
        self.attempts = 0
        self.shell = threading.Event()
        self.pty = None

    def check_auth_password(self, username, password):
        self.attempts += 1
        if self.case in ("shell", "disconnect") and (username, password) == ("demo", "loopback-only"):
            return paramiko.AUTH_SUCCESSFUL
        return paramiko.AUTH_FAILED

    def check_auth_publickey(self, username, key):
        self.attempts += 1
        if self.case == "keyauth" and username == "demo" and key.get_name() == "ssh-ed25519":
            return paramiko.AUTH_SUCCESSFUL
        return paramiko.AUTH_FAILED

    def get_allowed_auths(self, username):
        return "publickey,password"

    def check_channel_request(self, kind, channel_id):
        return paramiko.OPEN_SUCCEEDED if kind == "session" else paramiko.OPEN_FAILED_ADMINISTRATIVELY_PROHIBITED

    def check_channel_pty_request(self, channel, term, width, height, *args):
        self.pty = (term, width, height)
        return True

    def check_channel_shell_request(self, channel):
        self.shell.set()
        return True


def exercise(listener, case, key):
    conn, _ = listener.accept()
    check = Server(case)
    with paramiko.Transport(conn) as transport:
        transport.add_server_key(key)
        transport.start_server(server=check)
        channel = transport.accept(6)
        if case in ("shell", "disconnect", "keyauth"):
            assert channel and check.shell.wait(3)
            assert check.pty == (b"xterm", 50, 18)
            channel.settimeout(5)
            if case in ("shell", "keyauth"):
                command = b""
                while len(command) < 4:
                    data = channel.recv(16)
                    assert data
                    command += data
                assert command == b"top\r"
                time.sleep(0.100)  # Simulated slow remote echo.
                # Cross multiple receive buffers before updating the display.
                channel.sendall(b"row\r\n" * 1200 + b"\x1b[2J\x1b[HOK\r\n")
            assert channel.recv(1) == b""
        else:
            assert channel is None and not transport.is_authenticated()
            assert not transport.is_active()
        assert check.attempts == (0 if case in ("changed", "cancel") else 1)
    print("PASS", case, flush=True)


def main():
    key = paramiko.RSAKey.generate(2048)
    digest = hashlib.sha256(key.asbytes()).digest()
    fingerprint = "SHA256:" + base64.b64encode(digest).decode().rstrip("=")
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(12)
        args = [str(Path("ssh-test.exe").resolve()), str(listener.getsockname()[1]), fingerprint]
        proc = subprocess.Popen(args)
        try:
            for case in ("shell", "denied", "cancel", "disconnect", "changed", "keyauth", "keydenied"):
                exercise(listener, case, paramiko.RSAKey.generate(2048) if case == "changed" else key)
            assert proc.wait(timeout=8) == 0
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=5)


if __name__ == "__main__":
    main()
