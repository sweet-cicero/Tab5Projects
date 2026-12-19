"""Check a USB-A webcam on an idle Tab5. Leave USB power on for capture."""

import argparse
import re
import time

import serial


def status(port):
    port.write(b"\n!GTI\n")
    end = time.monotonic() + 2
    while time.monotonic() < end:
        line = port.readline().decode(errors="replace").strip()
        if line.startswith("[USB-A] power="):
            return line
    raise SystemExit("No status from the Tab5. Check the connection and stop capture.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="Tab5 USB serial port")
    args = parser.parse_args()
    with serial.Serial(args.port, 115200, timeout=0.25) as port:
        port.reset_input_buffer()
        line = status(port)
        if "power=0 busy=0" in line:
            port.write(b"!GTU\n")
        deadline = time.monotonic() + 25
        while not re.search(r"busy=0 .*UVC +\d+ x ", line):
            if time.monotonic() > deadline:
                raise SystemExit("No UVC mode. " + line)
            time.sleep(0.5)
            line = status(port)
        print(line, flush=True)
        port.write(b"!GTW\n")
        deadline = time.monotonic() + 12
        started = False
        while time.monotonic() < deadline:
            time.sleep(0.4)
            line = status(port)
            if "busy=1" in line:
                started = True
            elif started:
                print(line, flush=True)
                match = re.search(r"Camera test passed\. (\d+) frames", line)
                if match and int(match[1]) >= 10:
                    return
                break
    raise SystemExit("No verified webcam stream. " + line)


if __name__ == "__main__":
    main()
