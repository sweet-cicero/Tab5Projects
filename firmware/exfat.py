"""Build the ESP-IDF FatFS component with exFAT support for Arduino."""

import re
from pathlib import Path

Import("env")

platform = env.PioPlatform()
idf = platform.get_package_dir("framework-espidf")
if not idf:
    raise RuntimeError("Install the framework-espidf package from platformio.ini.")

fatfs = Path(idf) / "components" / "fatfs"
sdk = Path(platform.get_package_dir("framework-arduinoespressif32-libs"))
chip = env.BoardConfig().get("build.chip_variant")
headers = sdk / chip / "include" / "fatfs"

# exFAT changes FATFS, FIL, and FSIZE_t. All callers must use the same headers.
if not (headers / "src" / "ff.h").is_file():
    raise RuntimeError(f"Cannot find the Arduino FatFS headers in {headers}.")
for header in headers.glob("*/*.h"):
    source = fatfs / header.relative_to(headers)
    if not source.is_file() or source.read_bytes() != header.read_bytes():
        raise RuntimeError(
            f"Arduino and ESP-IDF have different versions of {header.name}. "
            "Use matching packages."
        )

# Quoted includes search the source directory first. Keep the modified
# configuration and its direct users together in the build directory.
stage = Path(env.subst("$BUILD_DIR")) / "exfat-src"
stage.mkdir(parents=True, exist_ok=True)
for name in ("ffconf.h", "ff.h", "diskio.h", "ff.c", "ffunicode.c"):
    data = (fatfs / "src" / name).read_bytes()
    if name == "ffconf.h":
        data, count = re.subn(
            rb"(?m)^#define\s+FF_FS_EXFAT\s+[01]\b", b"#define FF_FS_EXFAT 1", data
        )
        if count != 1:
            raise RuntimeError("Cannot set FF_FS_EXFAT in the ESP-IDF configuration.")
    target = stage / name
    if not target.exists() or target.read_bytes() != data:
        target.write_bytes(data)

# PlatformIO links these objects before the Arduino libfatfs.a archive.
env.Prepend(CPPPATH=[str(stage)])
env.BuildSources("$BUILD_DIR/exfat/src", str(stage))
env.BuildSources(
    "$BUILD_DIR/exfat",
    str(fatfs),
    src_filter=["+<diskio/*.c>", "+<port/freertos/ffsystem.c>", "+<vfs/*.c>"],
)

# Compile the USB disk driver against the same exFAT headers as the SD card.
usb = Path(env.subst("$PROJECT_DIR")) / "vendor/esp-usb"
env.Append(CPPPATH=[str(usb / d) for d in (
    "msc/include", "msc/private_include", "msc/include/esp_private", "uac/include")])
env.Append(CPPDEFINES=[
    ("USB_HOST_UAC_VER_MAJOR", 1), ("USB_HOST_UAC_VER_MINOR", 5), ("USB_HOST_UAC_VER_PATCH", 1),
    ("CONFIG_UAC_DEV_ADDR_LIST_MAX", 6), ("CONFIG_UAC_FREQ_NUM_MAX", 8),
    ("CONFIG_UAC_NUM_ISOC_URBS", 3), ("CONFIG_UAC_NUM_PACKETS_PER_URB", 3),
    ("CONFIG_UAC_RINGBUF_SAFE_DELETE_WAITING_MS", 50),
])
env.BuildSources("$BUILD_DIR/usb-classes", str(usb))
