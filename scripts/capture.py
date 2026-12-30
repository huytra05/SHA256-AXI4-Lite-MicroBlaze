"""Capture a single test or benchmark run. Open the port before starting MicroBlaze."""
import argparse
from pathlib import Path
import sys
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port", help="COM11 or /dev/ttyUSB1, for example")
parser.add_argument("output", type=Path)
parser.add_argument("--timeout", type=float, default=120, help="Seconds including wait for Run")
args = parser.parse_args()
try:
    import serial
except ImportError:
    parser.error("Install pyserial with python -m pip install pyserial")
args.output.parent.mkdir(parents=True, exist_ok=True)
with serial.Serial(args.port, 115200, timeout=0.25) as port, args.output.open("xb") as out:
    print("UART open. Start the application now.", flush=True)
    deadline = time.monotonic() + args.timeout
    pending = bytearray()
    while time.monotonic() < deadline:
        chunk = port.read_until(b"\n", size=4096)
        if not chunk:
            continue
        out.write(chunk)
        pending.extend(chunk)
        if not pending.endswith(b"\n"):
            continue
        line = pending.decode("ascii", errors="replace").strip()
        pending.clear()
        if line:
            print(line, flush=True)
        if line.startswith("Result:"):
            sys.exit(0 if "PASS" in line else 1)
        if line.startswith("XONG."):
            sys.exit(0)
    raise SystemExit("UART timeout. Partial log saved.")
