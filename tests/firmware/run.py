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
    for name in ("Arduino", "Preferences", "SD_MMC", "esp_heap_caps", "esp_rom_crc", "esp_timer",
                 "freertos/FreeRTOS", "freertos/queue", "freertos/semphr", "freertos/task"):
        (build / (name + ".h")).touch()
    (build / "M5Unified.h").touch()
    (build / "M5GFX.h").write_text("class M5GFX; class M5Canvas;\n")
    ui = firmware / "src/ui"
    for test in ("usb_formats_test", "serial_test", "camera_test", "camera_rate_test", "camera_photo_test", "capture_test", "media_test",
                 "write_test", "delete_test", "timer_test", "tof_test", "thermal_test", "port_log_test", "review_test",
                 "audio_gain_test", "audio_clip_test", "motion_clip_test", "stream_test", "options_test", "audit_fixes_test",
                 "audio_sync_test", "rf_baseline_test", "rf_scheduler_test", "rf_ui_test", "orientation_test",
                 "stars_safety_test", "gtx_protocol_test", "baseline_test", "delete_all_test", "plots_test"):
        root = build / (test + "_card")
        root.mkdir()
        sources = [tests / (test + ".cpp")]
        if test == "timer_test":
            sources.extend([ui / "ui_manager.cpp", ui / "ui_trace.cpp", ui / "ui_help.cpp",
                            ui / "ui_guide.cpp", ui / "ui_usb_banner.cpp"])
        if test == "gtx_protocol_test":
            sources.extend([ui / "ui_usb_banner.cpp", tests / "gtx_capture_bridge.cpp"])
        if test == "rf_ui_test":
            sources.append(ui / "ui_wireless.cpp")
        if test == "plots_test":
            sources.append(ui / "ui_plots.cpp")
        subprocess.run([
            "g++", "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Wpedantic",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-I", tests, "-I", build, "-I", firmware / "include",
            "-I", firmware / "src/hal", "-I", ui, "-I", firmware / "lib/MLX90640/src",
            *sources, "-o", build / test, "-lz",
        ], check=True)
        subprocess.run([build / test], cwd=root, check=True)
