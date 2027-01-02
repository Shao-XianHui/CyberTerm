"""Local integration fixture. No outbound connections, accounts or system SSH daemon."""
import base64
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
import socket
import subprocess
import tempfile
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
        if self.case == "temporary" and (username, password) == ("demo", "temporary-only"):
            return paramiko.AUTH_SUCCESSFUL
        if (self.case.startswith("multi") or self.case in ("shell", "disconnect", "sftp")) and (username, password) == ("demo", "loopback-only"):
            return paramiko.AUTH_SUCCESSFUL
        return paramiko.AUTH_FAILED

    def check_auth_publickey(self, username, key):
        self.attempts += 1
        if self.case in ("keyauth", "tempkey") and username == "demo" and key.get_name() == "ssh-ed25519":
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


class LocalSftpHandle(paramiko.SFTPHandle):
    def __init__(self, fobj, flags=0):
        super().__init__(flags)
        self.readfile = fobj
        self.writefile = fobj


class TestSftpServer(paramiko.SFTPServer):
    def _process(self, kind, request, msg):
        from paramiko.sftp import CMD_DATA, CMD_READ, CMD_CLOSE
        name = getattr(self.server, "opened", "")
        if kind == CMD_CLOSE and name == "badclose":
            self._send_status(request, paramiko.SFTP_FAILURE)
        elif kind == CMD_READ and name in ("zero", "badlen"):
            self._response(request, CMD_DATA, b"" if name == "zero" else b"x" * 4097)
        else:
            super()._process(kind, request, msg)


class LocalSftpInterface(paramiko.SFTPServerInterface):
    def __init__(self, server, root):
        super().__init__(server)
        self.root = Path(root)

    def _path(self, p):
        rel = p.lstrip("/")
        full = (self.root / rel).resolve()
        assert str(full).startswith(str(self.root.resolve()))
        return full

    def stat(self, path):
        p = self._path(path)
        if not p.exists():
            return paramiko.SFTP_NO_SUCH_FILE
        attrs = paramiko.SFTPAttributes.from_stat(os.stat(p))
        if p.name in ("unknown", "unknownbig"):
            attrs.st_size = None
        elif p.name == "short":
            attrs.st_size += 1
        elif p.name == "growth":
            attrs.st_size -= 1
        elif p.name == "changed" and not (self.root / "seen").exists():
            (self.root / "seen").touch()
            p.write_bytes(b"updated")
        return attrs

    def lstat(self, path):
        return self.stat(path)

    def open(self, path, flags, attr):
        p = self._path(path)
        self.opened = p.name
        p.parent.mkdir(parents=True, exist_ok=True)
        if flags & os.O_WRONLY:
            if (flags & os.O_EXCL) and p.exists():
                return paramiko.SFTP_FAILURE
            f = open(p, "wb")
        else:
            if not p.exists():
                return paramiko.SFTP_NO_SUCH_FILE
            f = open(p, "rb")
        return LocalSftpHandle(f, flags)

    def remove(self, path):
        p = self._path(path)
        if not p.exists():
            return paramiko.SFTP_NO_SUCH_FILE
        p.unlink()
        return paramiko.SFTP_OK

    def rename(self, oldpath, newpath):
        src, dst = self._path(oldpath), self._path(newpath)
        if not src.exists() or dst.exists():
            return paramiko.SFTP_FAILURE
        src.rename(dst)
        return paramiko.SFTP_OK

    def posix_rename(self, oldpath, newpath):
        src, dst = self._path(oldpath), self._path(newpath)
        if not src.exists():
            return paramiko.SFTP_NO_SUCH_FILE
        src.replace(dst)
        return paramiko.SFTP_OK


def exercise(listener, case, key, sftp_root=None, conn=None):
    if conn is None:
        conn, _ = listener.accept()
    if case == "nonssh":
        conn.sendall(b"SSH-1.5-BadProto\r\n")
        time.sleep(0.2)
        conn.close()
        print("PASS", case, flush=True)
        return
    check = Server(case)
    with paramiko.Transport(conn) as transport:
        transport.add_server_key(key)
        if case == "sftp":
            transport.set_subsystem_handler("sftp", TestSftpServer, LocalSftpInterface, root=sftp_root)
        transport.start_server(server=check)
        channel = transport.accept(8)
        if case == "sftp":
            assert channel
            while transport.is_active():
                time.sleep(0.05)
            print("PASS", case, flush=True)
            return
        if case.startswith("multi"):
            assert channel and check.shell.wait(3)
            channel.settimeout(15)
            mark = case[-1].encode()
            channel.sendall(b"\x1b[?1049h\x1b[2J\x1b[H" + mark + b"\x1b[6n")
            # One terminal answer and exactly one user byte per session.
            expected = b"\x1b[1;2R" + mark
            data = bytearray()
            while len(data) < len(expected):
                block = channel.recv(32)
                assert block
                data.extend(block)
            assert data == expected, repr(data)
            if mark == b"4":
                channel.close()
            else:
                channel.sendall(b"!")
                assert channel.recv(1) == b""
        elif case in ("shell", "disconnect", "keyauth", "temporary", "tempkey"):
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
                if case == "shell":
                    expected = b":home\rcd -\r\x01\x05"
                    received = bytearray()
                    channel.settimeout(12)
                    while len(received) < len(expected):
                        chunk = channel.recv(32)
                        assert chunk
                        received.extend(chunk)
                    assert received == expected, repr(received)
                    channel.sendall(b"\x1b[2J\x1b[HRAW OK")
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
        client_exe = os.environ.get("CT_SSH_CLIENT_EXE", "ssh-test.exe")
        args = [str(Path(client_exe).resolve()), str(listener.getsockname()[1]), fingerprint]
        proc = subprocess.Popen(args)
        try:
            with tempfile.TemporaryDirectory() as sftp_root:
                root = Path(sftp_root)
                for name in ("unknown", "zero", "short", "badlen", "badclose", "changed", "growth"):
                    (root / name).write_bytes(b"sample")
                for name in ("boundary1048577", "unknownbig"):
                    (root / name).write_bytes(b"Z" * 1048577)
                cases = ("shell", "temporary", "denied", "cancel", "disconnect", "changed",
                         "tempkey", "keyauth", "keydenied", "nonssh")
                for case in cases:
                    exercise(listener, case, paramiko.RSAKey.generate(2048) if case == "changed" else key)
                with ThreadPoolExecutor(max_workers=4) as pool:
                    jobs = [pool.submit(exercise, listener, f"multi{i}", key, conn=listener.accept()[0])
                            for i in range(1, 6)]
                    for job in jobs:
                        job.result()
                for case in ("sftp",) * (4 + 4 + 5 + 6 + 1 + 2):
                    exercise(listener, case, key, sftp_root=sftp_root)
                for n in (0, 1, 1048575, 1048576, 1048577):
                    data = (root / f"boundary{n}").read_bytes()
                    assert hashlib.sha256(data).digest() == hashlib.sha256((b"B" if n <= 1048576 else b"Z") * n).digest()
                assert (root / "changed").read_bytes() == b"updated"
                assert not list(root.glob(".ctscp.*"))
                # Verify uploaded files and hashes on the real SFTP server side.
                up_big = (Path(sftp_root) / "up_big.bin").read_bytes()
                assert len(up_big) == 9000 and hashlib.sha256(up_big).hexdigest() == hashlib.sha256(b"A" * 9000).hexdigest()
                up_empty = (Path(sftp_root) / "up_empty.bin").read_bytes()
                assert up_empty == b""
                print("PASS sftp integrity (SHA-256 verified)", flush=True)
            assert proc.wait(timeout=10) == 0
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=5)


if __name__ == "__main__":
    main()
