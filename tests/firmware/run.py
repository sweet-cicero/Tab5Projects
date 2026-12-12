"""Run the Tab5 capture tests with a temporary card and a simulated clock."""

from pathlib import Path
import subprocess
import tempfile

tests = Path(__file__).resolve().parent
firmware = tests.parents[1] / "firmware"
source = (firmware / "src/hal/hal_capture.cpp").read_text()

with tempfile.TemporaryDirectory(prefix="tab5-test-") as directory:
    build = Path(directory)
    # Use the test hardware interface for the card worker and replace only the mount path.
    if source.count('"/sdcard/GT"') != 1:
        raise RuntimeError("Check the card path before you run the test.")
    (build / "capture.cpp").write_text(source.replace('"/sdcard/GT"', '"GT"'))
    (build / "freertos").mkdir()
    for name in ("Arduino", "SD_MMC", "esp_heap_caps", "esp_rom_crc", "esp_timer",
                 "freertos/FreeRTOS", "freertos/queue", "freertos/semphr", "freertos/task"):
        (build / (name + ".h")).touch()
    (build / "M5Unified.h").touch()
    (build / "M5GFX.h").write_text("class M5GFX; class M5Canvas;\n")
    for test in ("camera_test", "capture_test", "write_test"):
        root = build / (test + "_card")
        root.mkdir()
        subprocess.run([
            "g++", "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Wpedantic",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-I", tests, "-I", build, "-I", firmware / "include",
            "-I", firmware / "src/hal",
            tests / (test + ".cpp"), "-o", build / test, "-lz",
        ], check=True)
        subprocess.run([build / test], cwd=root, check=True)
