"""Record ESP32 serial output and optionally query the Robot Kit status."""

import argparse
from pathlib import Path
import re
import time

import serial


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("log", type=Path)
    parser.add_argument("--seconds", type=float, default=12)
    parser.add_argument("--robot-status", action="store_true")
    parser.add_argument("--status-delay", type=float, default=6.0)
    args = parser.parse_args()
    console = serial.Serial(port=None, baudrate=115200, timeout=0.15)
    console.port = args.port
    console.dtr = console.rts = False
    console.open()
    raw = bytearray()
    start = time.monotonic()
    queried = False
    with console:
        while (elapsed := time.monotonic() - start) < args.seconds:
            if args.robot_status and elapsed > args.status_delay and not queried:
                console.write(b"\rstatus\r")
                queried = True
            raw.extend(console.read(4096))
    clean = re.sub(rb"\x1b\[[0-?]*[ -/]*[@-~]", b"", raw)
    content = clean.decode("utf-8", errors="replace").replace("\r\r\n", "\n").replace("\r\n", "\n")
    args.log.write_text(content, encoding="utf-8")
    print(f"{args.port}: captured {len(raw)} bytes")
