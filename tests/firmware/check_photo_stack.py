"""Run after pio run -d firmware. Check the ESP32-P4 photo path that tripped the stack guard."""

from pathlib import Path
import re
import shutil
import subprocess

firmware = Path(__file__).resolve().parents[2] / "firmware"
elf = firmware / ".pio/build/m5stack-tab5/firmware.elf"
tools = firmware / ".pio/packages/toolchain-riscv32-esp/bin"
if not tools.is_dir():
    tools = Path.home() / ".platformio/packages/toolchain-riscv32-esp/bin"
objdump = "riscv32-esp-elf-objdump"
source = (firmware / "src/hal/hal_capture.cpp").read_text()
budget = int(re.search(r'xTaskCreatePinnedToCore\(worker, "tab5_card", (\d+),', source)[1])

# The optimized build inlines mediaPath into savePhoto. Include both parts of
# large stack adjustments and the C library frames that host tests omit.
frames = dict.fromkeys(("vPortTaskWrapper", "worker", "record", "saveMedia", "savePhoto",
                        "snprintf", "_svfprintf_r"), 0)
code = subprocess.check_output([shutil.which(objdump) or tools / objdump, "-dC", elf], text=True)
name = None
for line in code.splitlines():
    if line.endswith(">:"):
        name = line.partition("<")[2].removeprefix("capture::(anonymous namespace)::").split("(")[0].removesuffix(">:")
    elif name in frames:
        change = re.search(r'\baddi\s+sp,sp,-(\d+)', line)
        if change:
            frames[name] += int(change[1])

for name, size in frames.items():
    if not size:
        raise SystemExit(f"Check the compiled call path. No stack adjustment found for {name}.")
remaining = budget - sum(frames.values())
print(f"Photo path uses {sum(frames.values())} of {budget} bytes. Margin = {remaining} bytes.")
# Allow for the task context, guard area, and nested library calls.
if remaining < 4096:
    raise SystemExit("The card task needs at least 4096 bytes of margin on the photo path.")
