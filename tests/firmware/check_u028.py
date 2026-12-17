"""Check a connected U028 with the Tab5 USB diagnostics. Run this test with pyserial."""

import argparse
import re
import time

import serial


def main():
    parser = argparse.ArgumentParser(description="Check live U028 readings on a Tab5 with Bench sim off.")
    parser.add_argument("port", help="Tab5 USB serial port")
    args = parser.parse_args()
    with serial.Serial(args.port, 115200, timeout=1) as port:
        port.reset_input_buffer()
        deadline = time.monotonic() + 20
        live = False
        samples = 0
        while time.monotonic() < deadline:
            line = port.readline().decode(errors="replace").strip()
            if "[TAB5-LIVE]" in line:
                live = "Grove=LIVE(m=0x2," in line
            if live and re.fullmatch(r"\[PORT-A\] U028 ambient=-?\d+\.\d+ C object=-?\d+\.\d+ C", line):
                print(line)
                live = False
                samples += 1
                if samples == 2:
                    return
    raise SystemExit("The Tab5 did not report two live U028 readings.")


if __name__ == "__main__":
    main()
