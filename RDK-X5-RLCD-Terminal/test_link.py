"""X5Link v1 serial smoke test. Only run against the test firmware."""
import argparse
from pathlib import Path
import secrets
import statistics
import time

import serial


def check(port, count):
    timings = []
    with serial.Serial(str(port), 115200, timeout=0.25, write_timeout=1,
                       exclusive=True) as link:
        link.reset_input_buffer()
        for _ in range(20):
            link.write(b"PING\n")
            if link.readline().rstrip() == b"X5LINK 1.0":
                break
        else:
            raise RuntimeError("X5Link handshake failed")
        print("PING -> X5LINK 1.0")
        for bad in (b"SHOW 1 " + b"x"*34, b"X"*80, b"SHOW -1 invalid"):
            link.write(bad + b"\n")
            if link.readline().rstrip() != b"ERR FORMAT":
                raise RuntimeError("Unexpected invalid-frame response")
        print("Rejected 3 malformed frames")
        base = secrets.randbelow(90000000)
        for i in range(count):
            seq = base + i
            msg = "Hello RDK X5" if i == count-1 else f"USB serial test {i+1:03d}"
            frame = f"SHOW {seq} {msg}\n".encode("ascii")
            start = time.monotonic_ns()
            link.write(frame[:5])
            link.write(frame[5:])
            reply = link.readline().rstrip().decode("ascii")
            ms = (time.monotonic_ns()-start)/1e6
            parts = reply.split(" ", 3)
            if (len(parts) != 4 or parts[:2] != ["ACK", str(seq)]
                    or not parts[2].isdigit() or parts[3] != msg):
                raise RuntimeError(f"Bad reply to {seq}: {reply!r}")
            timings.append(ms)
            print(f"{reply} | RTT {ms:.2f} ms")
        print(f"PASS {count}/{count}, median {statistics.median(timings):.2f} ms,"
              f" max {max(timings):.2f} ms")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=Path)
    parser.add_argument("--count", type=int, default=10)
    args = parser.parse_args()
    if not 1 <= args.count <= 1000:
        parser.error("count must be 1..1000")
    if args.port is None:
        devices = list(Path("/dev/serial/by-id").glob("usb-Espressif_USB_JTAG_serial_debug_unit_*-if00"))
        if len(devices) != 1:
            parser.error("Specify the X5Link device with --port")
        args.port = devices[0]
    check(args.port, args.count)
