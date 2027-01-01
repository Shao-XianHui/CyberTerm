"""Exercise the STEP 01 bind/handshake probe on IPv4 loopback only."""
import io
import socket
import subprocess
import threading

import paramiko
from cryptography.hazmat.primitives import serialization as ser
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey


def new_key():
    pem = Ed25519PrivateKey.generate().private_bytes(
        ser.Encoding.PEM, ser.PrivateFormat.OpenSSH, ser.NoEncryption())
    return paramiko.Ed25519Key.from_private_key(io.StringIO(pem.decode()))


def check(server):
    owner = new_key()
    server.stdin.write(owner.get_base64()+"\n")
    server.stdin.flush()
    port, pinned = server.stdout.readline().split()
    address = ("127.0.0.1", int(port))
    with socket.create_connection(address, timeout=5):
        pass  # interrupted key exchange
    for name, key, allowed in [("ct", new_key(), False), ("other", owner, False),
                               ("ct", owner, True), ("ct", owner, True)]:
        with socket.create_connection(address, timeout=5) as sock, paramiko.Transport(sock) as t:
            t.start_client(timeout=5)
            assert t.get_remote_server_key().get_base64() == pinned
            try:
                t.auth_publickey(name, key)
            except paramiko.AuthenticationException:
                assert not allowed
            assert t.is_authenticated() == allowed
            if allowed:
                with t.open_session(timeout=5) as channel:
                    channel.settimeout(5)
                    assert channel.makefile("rb").read(2) == b"OK"
    assert server.wait(timeout=5) == 0


if __name__ == "__main__":
    with subprocess.Popen(["./ssh-inbound.exe"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True) as server:
        watchdog = threading.Timer(40, server.kill)
        watchdog.start()
        try:
            check(server)
        finally:
            watchdog.cancel()
            if server.poll() is None:
                server.kill()
    print("PASS inbound loopback: aborted KEX, wrong key/user, signed auth x2, channel and fd cleanup")
