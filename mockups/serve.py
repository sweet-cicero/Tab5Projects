#!/usr/bin/env python3
"""Zero-dependency local development server for M5Stack Tab5 UI mockups."""

import argparse
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import sys

sys.dont_write_bytecode = True
MOCKUPS_DIR = Path(__file__).resolve().parent


class NoCacheHTTPRequestHandler(SimpleHTTPRequestHandler):
    """Serves files from mockups/ with no-cache headers for local development."""

    def end_headers(self) -> None:
        self.send_header("Cache-Control", "no-store, no-cache, must-revalidate, max-age=0")
        self.send_header("Pragma", "no-cache")
        self.send_header("Expires", "0")
        super().end_headers()


class ReusableThreadingHTTPServer(ThreadingHTTPServer):
    allow_reuse_address = True
    daemon_threads = True


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Serve the DonniesTab5 M5Stack Tab5 UI mockup showcase website."
    )
    parser.add_argument(
        "--host",
        default="127.0.0.1",
        help="Host interface to bind (default: 127.0.0.1)",
    )
    parser.add_argument(
        "--port",
        type=int,
        default=8765,
        help="TCP port to listen on (default: 8765)",
    )
    args = parser.parse_args()

    handler = partial(NoCacheHTTPRequestHandler, directory=str(MOCKUPS_DIR))
    with ReusableThreadingHTTPServer((args.host, args.port), handler) as server:
        url = f"http://{args.host}:{args.port}/"
        print(f"DonniesTab5 mockup server listening at {url}", flush=True)
        print(f"Serving directory: {MOCKUPS_DIR}", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            print("\nShutting down mockup server.", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
