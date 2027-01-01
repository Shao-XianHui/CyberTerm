"""L3 real-client loopback test against CyberTerm V3.1 Sshd + RemoteShell."""
import io
import socket
import subprocess
import threading
import time

import paramiko
from cryptography.hazmat.primitives import serialization as ser
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey


def new_key():
    pem = Ed25519PrivateKey.generate().private_bytes(
        ser.Encoding.PEM, ser.PrivateFormat.OpenSSH, ser.NoEncryption())
    return paramiko.Ed25519Key.from_private_key(io.StringIO(pem.decode()))


def read_until(chan, token, timeout=5.0):
    deadline = time.monotonic() + timeout
    buf = ""
    while time.monotonic() < deadline:
        if chan.recv_ready():
            buf += chan.recv(4096).decode("utf-8", errors="replace")
            if token in buf:
                return buf
        elif chan.closed or chan.eof_received:
            break
        else:
            time.sleep(0.02)
    return buf


def run_test(server):
    owner = new_key()
    server.stdin.write(f"ssh-ed25519 {owner.get_base64()} test@lab\n")
    server.stdin.flush()
    port_s, host_b64 = server.stdout.readline().split()
    addr = ("127.0.0.1", int(port_s))

    # 1. Wrong user & wrong key rejected
    for name, key in [("root", owner), ("ct", new_key())]:
        with socket.create_connection(addr, timeout=5) as sock, paramiko.Transport(sock) as t:
            t.start_client(timeout=5)
            assert t.get_remote_server_key().get_base64() == host_b64
            try:
                t.auth_publickey(name, key)
                raise AssertionError(f"Expected auth failure for {name}")
            except paramiko.AuthenticationException:
                pass

    # 2a. Valid auth, exec_command must be rejected
    with socket.create_connection(addr, timeout=5) as sock, paramiko.Transport(sock) as t:
        t.start_client(timeout=5)
        assert t.get_remote_server_key().get_base64() == host_b64
        t.auth_publickey("ct", owner)
        assert t.is_authenticated()
        ch = t.open_session(timeout=5)
        ch.settimeout(5)
        try:
            ch.exec_command("info")
            raise AssertionError("exec_command should be rejected")
        except paramiko.SSHException:
            pass
        ch.close()

    # 2b. Valid user & key, allow single PTY + shell, reject 2nd channel, test resize & commands
    with socket.create_connection(addr, timeout=5) as sock, paramiko.Transport(sock) as t:
        t.start_client(timeout=5)
        assert t.get_remote_server_key().get_base64() == host_b64
        t.auth_publickey("ct", owner)
        assert t.is_authenticated()

        ch = t.open_session(timeout=5)
        ch.settimeout(5)
        ch.get_pty(term="xterm", width=80, height=24)
        ch.invoke_shell()

        banner = read_until(ch, "$ ")
        assert "CyberTerm Remote Shell" in banner, banner

        # Second session channel on same transport must be rejected
        try:
            ch2 = t.open_session(timeout=2)
            ch2.close()
            raise AssertionError("second session channel should be rejected")
        except paramiko.SSHException:
            pass

        # Resize PTY to 160x50 and drain the single-line prompt redraw
        ch.resize_pty(width=160, height=50)
        read_until(ch, "$ ")

        def cmd(line):
            ch.send(line + "\r")
            deadline = time.monotonic() + 5.0
            buf = ""
            while time.monotonic() < deadline:
                if chan_ready := ch.recv_ready():
                    buf += ch.recv(4096).decode("utf-8", errors="replace")
                    if "\r\n" in buf and buf.endswith("$ "):
                        return buf
                elif ch.closed or ch.eof_received:
                    break
                else:
                    time.sleep(0.02)
            return buf

        out = cmd("help")
        assert "info" in out and "cat" in out, out
        out = cmd("info")
        assert "V3.1" in out and "MAC" not in out, out
        out = cmd("uname")
        assert "CyberTerm V3.1" in out, out
        out = cmd("pwd")
        assert "/" in out, out
        out = cmd("ls")
        assert "note.txt" in out, out
        out = cmd("cat note.txt")
        assert "V3.1 loopback file content" in out and "Line 2" in out, out
        out = cmd("cat ../.history")
        assert "Error" in out and "local-secret-history" not in out, out
        out = cmd("ps")
        assert "Denied" in out, out
        out = cmd("info > out.txt")
        assert "Denied" in out, out

        # Clean exit
        ch.send("exit\r")
        deadline = time.monotonic() + 5.0
        while time.monotonic() < deadline and not ch.exit_status_ready():
            if ch.recv_ready():
                ch.recv(4096)
            time.sleep(0.02)
        assert ch.recv_exit_status() == 0
        ch.close()

    # 3. Second sequential login succeeds after clean exit
    with socket.create_connection(addr, timeout=5) as sock, paramiko.Transport(sock) as t:
        t.start_client(timeout=5)
        assert t.get_remote_server_key().get_base64() == host_b64
        t.auth_publickey("ct", owner)
        ch = t.open_session(timeout=5)
        ch.get_pty(term="xterm", width=100, height=30)
        ch.invoke_shell()
        assert "CyberTerm Remote Shell" in read_until(ch, "$ ")
        ch.send("exit\r")
        assert ch.recv_exit_status() == 0
        ch.close()

    server.stdin.write("STOP\n")
    server.stdin.flush()
    assert server.wait(timeout=5) == 0


if __name__ == "__main__":
    with subprocess.Popen(["./ssh-sshd-loopback.exe"], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as server:
        watchdog = threading.Timer(45, server.kill)
        watchdog.start()
        try:
            run_test(server)
        finally:
            watchdog.cancel()
            if server.poll() is None:
                server.kill()
    print("PASS V3.1 SSHD L3 loopback: host verify, auth, PTY, 160x50 resize, read-only shell, share isolation, clean re-login")
