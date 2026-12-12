#!/usr/bin/env python3
"""Pack the review page and its local assets in one HTML file."""

import base64
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parent
PROJECT = ROOT / "ghosttrap"
OUTPUT = ROOT / "dist" / "GhostTrap.html"
TYPES = {".woff2": "font/woff2", ".webp": "image/webp", ".svg": "image/svg+xml"}


def data_url(path):
    payload = base64.b64encode(path.read_bytes()).decode("ascii")
    return f"data:{TYPES[path.suffix]};base64,{payload}"


def build():
    html = (ROOT / "index.html").read_text(encoding="utf-8")
    styles = re.compile(r'<link rel="stylesheet" href="([^"]+)">')
    scripts = re.compile(r'<script defer src="([^"]+)"></script>')
    embedded = set()

    def include_url(match):
        path = PROJECT / match[1]
        embedded.add(path)
        return f"url('{data_url(path)}')"

    def include_css(match):
        css = (ROOT / match[1]).read_text(encoding="utf-8")
        css = re.sub(r"url\(['\"]?([^)'\"]+)['\"]?\)", include_url, css)
        return f"<style>\n{css}</style>"

    html = styles.sub(include_css, html)
    logo = "ghosttrap/assets/ghost.svg"
    html = html.replace(logo, data_url(ROOT / logo))
    images = {p.stem: data_url(p) for p in sorted((PROJECT / "assets").glob("*-preview.webp")) if p not in embedded}
    code = [f"window.ghostImages = {json.dumps(images)};"]
    # Inline scripts cannot use defer. Run the scripts after the controls exist.
    for source in scripts.findall(html):
        code.append((ROOT / source).read_text(encoding="utf-8"))
    html = scripts.sub("", html)
    licenses = [p.read_text(encoding="utf-8") for p in sorted((PROJECT / "fonts").glob("*-license.txt"))]
    extras = "<!--\n" + "\n".join(licenses) + "\n-->\n<script>\n" + "\n".join(code) + "</script>\n"
    return html.replace("</body>", extras + "</body>")


if __name__ == "__main__":
    OUTPUT.parent.mkdir(exist_ok=True)
    OUTPUT.write_text(build(), encoding="utf-8")
    print(f"Saved {OUTPUT}")
