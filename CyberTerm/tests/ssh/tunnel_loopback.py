"""L3 nested-SSH loopback test: mock frps 0.70.1 SSH gateway + V3.2 Tunnel + inner SSHD."""
import base64
import hashlib
import io
import select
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


def key_sha256(key):
    digest = hashlib.sha256(key.asbytes()).digest()
    return "SHA256:" + base64.b64encode(digest).decode("ascii").rstrip("=")


class MockFrpsServer(paramiko.ServerInterface):
    def __init__(self, allowed_b64, expected_proxy, expected_port):
        self.allowed_b64 = allowed_b64
        self.expected_proxy = expected_proxy
        self.expected_port = expected_port
        self.forward_requested = False
        self.exec_ok = threading.Event()
        self.ctrl_chan = None

    def check_channel_request(self, kind, chanid):
        return paramiko.OPEN_SUCCEEDED if kind == "session" else paramiko.OPEN_FAILED_ADMINISTRATIVELY_PROHIBITED

    def check_auth_publickey(self, username, key):
        if username == "v0" and key.get_base64() == self.allowed_b64:
            return paramiko.AUTH_SUCCESSFUL
        return paramiko.AUTH_FAILED

    def get_allowed_auths(self, username):
        return "publickey"

    def check_port_forward_request(self, address, port):
        if port == 80:
            self.forward_requested = True
            return 80
        return False

    def check_channel_exec_request(self, channel, command):
        cmd = command.decode("utf-8", errors="replace").strip()
        expected = f"tcp --proxy_name {self.expected_proxy} --remote_port {self.expected_port}"
        if cmd != expected or not self.forward_requested:
            return False
        self.ctrl_chan = channel
        receipt = (
            "frp (via SSH)\r\n"
            f"Type: tcp\r\n"
            f"ProxyName: {self.expected_proxy}\r\n"
            f"RemoteAddress: 127.0.0.1:{self.expected_port}\r\n"
        )
        channel.sendall(receipt.encode("ascii"))
        self.exec_ok.set()
        return True


def bridge_socket_to_channel(sock, chan):
    sock.setblocking(False)
    try:
        while not chan.closed:
            r, _, _ = select.select([sock, chan], [], [], 0.05)
            if sock in r:
                try:
                    data = sock.recv(2048)
                except BlockingIOError:
                    data = None
                if data == b"":
                    chan.shutdown_write()
                    break
                if data:
                    chan.sendall(data)
            if chan in r and chan.recv_ready():
                data = chan.recv(2048)
                if not data:
                    break
                sock.sendall(data)
            if chan.eof_received and not chan.recv_ready():
                break
    except OSError:
        pass
    finally:
        try:
            sock.close()
        except OSError:
            pass
        try:
            chan.close()
        except OSError:
            pass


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


def run_test(proc):
    gw_key = new_key()
    owner_key = new_key()

    # Bind gateway SSH port and proxy TCP port on 127.0.0.1
    gw_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    gw_sock.bind(("127.0.0.1", 0))
    gw_sock.listen(2)
    gw_port = gw_sock.getsockname()[1]

    proxy_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    proxy_sock.bind(("127.0.0.1", 0))
    proxy_sock.listen(2)
    proxy_port = proxy_sock.getsockname()[1]

    proc.stdin.write(f"{gw_port} {proxy_port} {key_sha256(gw_key)}\n")
    proc.stdin.write(f"ssh-ed25519 {owner_key.get_base64()} owner@test\n")
    proc.stdin.flush()

    device_host_b64, tunnel_client_b64 = proc.stdout.readline().split()
    assert device_host_b64 != gw_key.get_base64()

    stop_gw = threading.Event()
    server_iface = MockFrpsServer(tunnel_client_b64, "ct-nested", proxy_port)

    def gw_thread():
        gw_sock.settimeout(10)
        conn, _ = gw_sock.accept()
        t = paramiko.Transport(conn)
        t.add_server_key(gw_key)
        t.start_server(server=server_iface)
        assert server_iface.exec_ok.wait(timeout=10)
        proxy_sock.settimeout(0.2)
        while not stop_gw.is_set() and t.is_active():
            try:
                client_sock, peer = proxy_sock.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            fwd = t.open_forwarded_tcpip_channel(peer, ("127.0.0.1", 80))
            if fwd is None:
                client_sock.close()
                continue
            threading.Thread(target=bridge_socket_to_channel, args=(client_sock, fwd), daemon=True).start()
        t.close()
        conn.close()

    gt = threading.Thread(target=gw_thread, daemon=True)
    gt.start()

    proc.stdin.write("GO\n")
    proc.stdin.flush()

    assert proc.stdout.readline().strip() == "ONLINE"

    # Connect inner SSH client through the mock gateway proxy port!
    with socket.create_connection(("127.0.0.1", proxy_port), timeout=5) as sock, paramiko.Transport(sock) as inner:
        inner.start_client(timeout=5)
        # Inner host key MUST be the device's SSHD host key, NOT the gateway key!
        assert inner.get_remote_server_key().get_base64() == device_host_b64
        inner.auth_publickey("ct", owner_key)
        assert inner.is_authenticated()

        ch = inner.open_session(timeout=5)
        ch.settimeout(5)
        ch.get_pty(term="xterm", width=120, height=40)
        ch.invoke_shell()
        banner = read_until(ch, "$ ")
        assert "CyberTerm Remote Shell" in banner, banner

        def cmd(line):
            ch.send(line + "\r")
            deadline = time.monotonic() + 5.0
            buf = ""
            while time.monotonic() < deadline:
                if ch.recv_ready():
                    buf += ch.recv(4096).decode("utf-8", errors="replace")
                    if "\r\n" in buf and buf.endswith("$ "):
                        return buf
                elif ch.closed or ch.eof_received:
                    break
                else:
                    time.sleep(0.02)
            return buf

        out = cmd("info")
        assert "V3.2" in out and "MAC" not in out, out
        out = cmd("cat note.txt")
        assert "Nested V3.2 payload" in out and "End" in out, out
        out = cmd("cat ../.history")
        assert "Error" in out and "secret-history" not in out, out
        out = cmd("tunnel status")
        assert "Denied" in out, out

        ch.send("exit\r")
        assert ch.recv_exit_status() == 0
        ch.close()

    stop_gw.set()
    proc.stdin.write("STOP\n")
    proc.stdin.flush()
    assert proc.wait(timeout=10) == 0
    gt.join(timeout=3)
    gw_sock.close()
    proxy_sock.close()


if __name__ == "__main__":
    with subprocess.Popen(["./ssh-tunnel-loopback.exe"], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as proc:
        watchdog = threading.Timer(45, proc.kill)
        watchdog.start()
        try:
            run_test(proc)
        finally:
            watchdog.cancel()
            if proc.poll() is None:
                proc.kill()
    print("PASS V3.2 nested-SSH L3 loopback: frps gateway auth/receipt, forwarded-tcpip bridge, inner SSHD host verify, read-only shell")
