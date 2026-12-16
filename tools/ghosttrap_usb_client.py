#!/usr/bin/env python3
"""
Ghost Trap Tab5 — Reference USB File Transfer Client (!GTX Protocol v1/v2).

Companion CLI & library for M5Stack Tab5 (ESP32-P4 USB-Serial-JTAG,
VID 0x303A / PID 0x1001). Protocol v1 is strictly read-only; explicit v2
negotiation (`HELLO 2`) adds confirmed single-finding deletion (`DEL_FINDING`).
Works with Python 3 standard library only on Linux/POSIX (via termios with
~HUPCL and zero DTR/RTS toggles) and optionally uses pyserial on Windows
(with DTR/RTS disabled before open to prevent ESP32-P4 auto-reset).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import select
import signal
import struct
import sys
import threading
import time
import zlib
from abc import ABC, abstractmethod
from dataclasses import asdict, dataclass
from enum import IntEnum
from pathlib import Path
from typing import Callable, Iterable, List, Optional, Sequence, Tuple

try:
    import termios  # type: ignore[attr-defined]
except ImportError:  # pragma: no cover - Windows
    termios = None


# ============================================================================
# 1. Wire Constants & Enumerations (byte-for-byte with gtx_protocol.h)
# ============================================================================

MAGIC = 0x01585447
MAGIC_BYTES = b"GTX\x01"
PROTO_VER = 1
PROTO_VER_V2 = 2
SUPPORTED_PROTO_VERS = (PROTO_VER, PROTO_VER_V2)
HEADER_SIZE = 24
CRC_SIZE = 4
MAX_PAYLOAD = 4096
MAX_FRAME_SIZE = HEADER_SIZE + MAX_PAYLOAD + CRC_SIZE  # 4124
MAX_CMD_LINE = 160
MAX_SESSION_PART_SEC = 8 * 3600
HEADER_STRUCT = struct.Struct("<IBBBBIIII")

USB_VID = 0x303A
USB_PID = 0x1001
EXPECTED_DEVICE = "GhostTrap-Tab5"

FLAG_EOF = 0x01
FLAG_MORE_CHUNKS = 0x02
FLAG_CAPTURE_ACTIVE = 0x04
FLAG_SD_MOUNTED = 0x08

DEFAULT_TIMEOUT_S = 3.0
DISCOVER_TIMEOUT_S = 1.5
DELETE_TIMEOUT_S = 45.0
DEFAULT_RETRIES = 3


class MsgType(IntEnum):
    HELLO = 0x01
    STATUS = 0x02
    LIST = 0x03
    SESSION = 0x04
    FILES = 0x05
    ROOT = 0x06
    DATA = 0x07
    ACK = 0x08
    ERROR = 0x7F


VALID_MSG_TYPES = frozenset(m.value for m in MsgType)


class Status(IntEnum):
    OK = 0x00
    BUSY = 0x01
    NO_SD = 0x02
    NOT_FOUND = 0x03
    BAD_REQ = 0x04
    STALE = 0x05
    BAD_RANGE = 0x06
    IO_ERR = 0x07
    CANCELED = 0x08
    UNSUPPORTED_VER = 0x09
    TOO_LARGE = 0x0A


# ============================================================================
# 2. Exceptions & Data Models
# ============================================================================


class GtxError(Exception):
    """Base error for !GTX USB client failures."""


class GtxTransportError(GtxError):
    """Raised on serial I/O error or physical USB disconnect."""


class GtxTimeoutError(GtxError):
    """Raised when waiting for a response frame times out."""


class GtxCrcError(GtxError):
    """Raised when a received binary frame fails IEEE 802.3 CRC-32 validation."""


class GtxProtocolError(GtxError):
    """Raised when the Tab5 responds with a non-OK protocol status code."""

    def __init__(self, status: Status, message: str, frame: Optional[GtxFrame] = None):
        self.status = status
        self.reason = message
        self.frame = frame
        super().__init__(f"{status.name} (0x{int(status):02X}): {message}")


class GtxCanceledError(GtxProtocolError):
    """Raised when a transfer is canceled on the Tab5 or via Ctrl-C."""

    def __init__(self, message: str = "transfer canceled", frame: Optional[GtxFrame] = None):
        super().__init__(Status.CANCELED, message, frame)


@dataclass(frozen=True)
class GtxFrame:
    magic: int
    proto_ver: int
    msg_type: MsgType
    status: Status
    flags: int
    req_id: int
    payload_len: int
    arg0: int
    arg1: int
    payload: bytes
    crc32: int

    @property
    def is_eof(self) -> bool:
        return bool(self.flags & FLAG_EOF)

    @property
    def has_more(self) -> bool:
        return bool(self.flags & FLAG_MORE_CHUNKS)

    @property
    def capture_active(self) -> bool:
        return bool(self.flags & FLAG_CAPTURE_ACTIVE)

    @property
    def sd_mounted(self) -> bool:
        return bool(self.flags & FLAG_SD_MOUNTED)


@dataclass(frozen=True)
class HelloInfo:
    proto: int
    fw: str
    device: str
    device_id: str
    max_chunk: int
    caps: Tuple[str, ...]
    flags: int
    raw: dict

    @property
    def capture_active(self) -> bool:
        return bool(self.flags & FLAG_CAPTURE_ACTIVE)

    @property
    def sd_mounted(self) -> bool:
        return bool(self.flags & FLAG_SD_MOUNTED)

    @property
    def supports_delete_v2(self) -> bool:
        return "DELETE_V2" in self.caps


@dataclass(frozen=True)
class StatusInfo:
    capture: bool
    sd: bool
    batt_pct: int
    batt_mv: int
    sessions: int
    epoch: int
    transfer: str
    uptime_s: int
    flags: int
    raw: dict


@dataclass(frozen=True)
class SessionSummary:
    session_id: str
    log_ver: str
    start: str
    duration_s: int
    findings: int
    starred: int
    status: str
    has_bak: bool
    total_bytes: int


@dataclass(frozen=True)
class SessionDetail:
    session_id: str
    log_ver: str
    start: str
    duration_s: int
    findings: int
    starred: int
    status: str
    has_log: bool
    has_bak: bool
    has_stars: bool
    has_stars_bak: bool
    file_count: int
    total_bytes: int
    epoch: int
    raw: dict


@dataclass(frozen=True)
class FileEntry:
    file_id: str
    rel_path: str
    size: int
    mtime: int
    etag: str
    kind: str


@dataclass(frozen=True)
class DataChunk:
    offset: int
    file_size: int
    data: bytes
    eof: bool
    flags: int


@dataclass(frozen=True)
class DiscoveredDevice:
    port: str
    hello: HelloInfo


@dataclass(frozen=True)
class DownloadResult:
    file_id: str
    dest: Path
    file_size: int
    bytes_transferred: int
    elapsed_s: float
    skipped: bool = False
    resumed_from: int = 0
    restarted_stale: bool = False
    etag: Optional[str] = None

    @property
    def throughput_kbps(self) -> float:
        if self.elapsed_s <= 0.0 or self.bytes_transferred <= 0:
            return 0.0
        return (self.bytes_transferred / 1024.0) / self.elapsed_s


# ============================================================================
# 3. IEEE 802.3 CRC-32, ETag & Binary Frame Encoding / Decoding
# ============================================================================


def crc32_ieee(data: bytes) -> int:
    """IEEE 802.3 CRC-32 (poly 0xEDB88320, init 0xFFFFFFFF, xorout 0xFFFFFFFF)."""
    return zlib.crc32(data) & 0xFFFFFFFF


def compute_etag(storage_epoch: int, file_size: int, mtime: int, file_id: str) -> int:
    """Deterministic 32-bit ETag matching gtx::compute_etag in firmware."""
    meta = struct.pack("<IQQ", storage_epoch & 0xFFFFFFFF, file_size, mtime)
    return crc32_ieee(meta + file_id.encode("ascii"))


def format_etag(etag: int) -> str:
    return f"{etag & 0xFFFFFFFF:08X}"


def encode_frame(
    msg_type: int,
    status: int,
    flags: int,
    req_id: int,
    arg0: int = 0,
    arg1: int = 0,
    payload: bytes = b"",
    *,
    proto_ver: int = PROTO_VER,
) -> bytes:
    """Encode a complete !GTX v1 binary frame (24 B header + payload + 4 B LE CRC-32)."""
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload length {len(payload)} exceeds max {MAX_PAYLOAD}")
    hdr = HEADER_STRUCT.pack(
        MAGIC,
        proto_ver & 0xFF,
        int(msg_type) & 0xFF,
        int(status) & 0xFF,
        flags & 0xFF,
        req_id & 0xFFFFFFFF,
        len(payload) & 0xFFFFFFFF,
        arg0 & 0xFFFFFFFF,
        arg1 & 0xFFFFFFFF,
    )
    body = hdr + payload
    crc = crc32_ieee(body)
    return body + struct.pack("<I", crc)


def decode_frame(raw: bytes) -> GtxFrame:
    """Decode and strictly verify one complete binary frame."""
    if len(raw) < HEADER_SIZE + CRC_SIZE:
        raise ValueError(f"frame too short: {len(raw)} bytes")
    magic, proto_ver, msg_type_i, status_i, flags, req_id, payload_len, arg0, arg1 = (
        HEADER_STRUCT.unpack_from(raw, 0)
    )
    if magic != MAGIC:
        raise ValueError(f"invalid magic: 0x{magic:08X}")
    if proto_ver not in SUPPORTED_PROTO_VERS:
        raise ValueError(f"unsupported proto_ver: {proto_ver}")
    if payload_len > MAX_PAYLOAD:
        raise ValueError(f"payload_len {payload_len} exceeds max {MAX_PAYLOAD}")
    expected_len = HEADER_SIZE + payload_len + CRC_SIZE
    if len(raw) != expected_len:
        raise ValueError(f"frame length mismatch: got {len(raw)}, expected {expected_len}")

    expected_crc = struct.unpack_from("<I", raw, HEADER_SIZE + payload_len)[0]
    actual_crc = crc32_ieee(raw[: HEADER_SIZE + payload_len])
    if expected_crc != actual_crc:
        raise GtxCrcError(
            f"CRC-32 mismatch: expected 0x{expected_crc:08X}, computed 0x{actual_crc:08X}"
        )

    try:
        msg_type = MsgType(msg_type_i)
    except ValueError as exc:
        raise ValueError(f"unknown msg_type: 0x{msg_type_i:02X}") from exc

    try:
        status = Status(status_i)
    except ValueError as exc:
        raise ValueError(f"unknown status: 0x{status_i:02X}") from exc

    return GtxFrame(
        magic=magic,
        proto_ver=proto_ver,
        msg_type=msg_type,
        status=status,
        flags=flags,
        req_id=req_id,
        payload_len=payload_len,
        arg0=arg0,
        arg1=arg1,
        payload=raw[HEADER_SIZE : HEADER_SIZE + payload_len],
        crc32=expected_crc,
    )


def normalize_session_id(session_id: str | int) -> str:
    """Normalize '7' or '00000007' into an 8-digit non-zero session ID."""
    if isinstance(session_id, int):
        val = session_id
    else:
        s = str(session_id).strip()
        if not s or not s.isdigit() or len(s) > 8:
            raise ValueError(f"invalid session id: {session_id!r}")
        val = int(s, 10)
    if val <= 0 or val > 99_999_999:
        raise ValueError(f"session id out of range (1..99999999): {session_id!r}")
    return f"{val:08d}"


def parse_kv_payload(payload: bytes) -> dict:
    """Parse LF-delimited key=value lines (forward-compatible: preserves unknown keys)."""
    result = {}
    text = payload.decode("utf-8", errors="replace")
    for line in text.splitlines():
        if "=" not in line:
            continue
        k, v = line.split("=", 1)
        result[k.strip()] = v.strip()
    return result


def parse_list_payload(payload: bytes) -> List[SessionSummary]:
    """Parse 9-column TSV output from LIST."""
    out: List[SessionSummary] = []
    text = payload.decode("utf-8", errors="replace")
    for line in text.splitlines():
        if not line:
            continue
        cols = line.split("\t")
        if len(cols) < 9:
            raise GtxError(f"malformed LIST row (expected >=9 columns): {line!r}")
        out.append(
            SessionSummary(
                session_id=cols[0],
                log_ver=cols[1],
                start=cols[2],
                duration_s=int(cols[3]),
                findings=int(cols[4]),
                starred=int(cols[5]),
                status=cols[6],
                has_bak=(cols[7] == "1"),
                total_bytes=int(cols[8]),
            )
        )
    return out


def parse_files_payload(payload: bytes) -> List[FileEntry]:
    """Parse 6-column TSV output shared by FILES and ROOT."""
    out: List[FileEntry] = []
    text = payload.decode("utf-8", errors="replace")
    for line in text.splitlines():
        if not line:
            continue
        cols = line.split("\t")
        if len(cols) < 6:
            raise GtxError(f"malformed FILES/ROOT row (expected >=6 columns): {line!r}")
        out.append(
            FileEntry(
                file_id=cols[0],
                rel_path=cols[1],
                size=int(cols[2]),
                mtime=int(cols[3]),
                etag=cols[4].upper(),
                kind=cols[5],
            )
        )
    return out


# ============================================================================
# 4. Serial Transports (Stdlib POSIX termios + Optional pyserial for Windows)
# ============================================================================


class SerialTransport(ABC):
    """Abstract byte-stream transport for !GTX serial communication."""

    @property
    @abstractmethod
    def is_open(self) -> bool:
        ...

    @abstractmethod
    def open(self) -> None:
        ...

    @abstractmethod
    def close(self) -> None:
        ...

    @abstractmethod
    def write_all(self, data: bytes, timeout: float = 1.0) -> None:
        ...

    @abstractmethod
    def read_some(self, max_bytes: int, timeout: float) -> bytes:
        ...

    @abstractmethod
    def drain_input(self) -> None:
        ...


class PosixSerialTransport(SerialTransport):
    """Stdlib-only Linux/POSIX serial transport using raw termios with ~HUPCL.

    Never toggles TIOCM_DTR or TIOCM_RTS so the ESP32-P4 is never reset.
    """

    def __init__(self, port: str, baudrate: int = 115200):
        self.port = port
        self.baudrate = baudrate
        self._fd: Optional[int] = None

    @property
    def is_open(self) -> bool:
        return self._fd is not None

    def open(self) -> None:
        if termios is None:
            raise GtxTransportError("POSIX termios is unavailable on this platform")
        if self._fd is not None:
            return
        try:
            fd = os.open(self.port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        except OSError as exc:
            raise GtxTransportError(f"failed to open {self.port}: {exc}") from exc

        try:
            attrs = termios.tcgetattr(fd)
            # Raw 8N1 mode, no flow control, clear HUPCL so close() never drops DTR
            attrs[0] = 0  # iflag
            attrs[1] = 0  # oflag
            cflag = attrs[2]
            cflag &= ~(termios.CSIZE | termios.PARENB | termios.CSTOPB | termios.HUPCL)
            if hasattr(termios, "CRTSCTS"):
                cflag &= ~termios.CRTSCTS
            cflag |= termios.CS8 | termios.CREAD | termios.CLOCAL
            attrs[2] = cflag
            attrs[3] = 0  # lflag
            speed = getattr(termios, f"B{self.baudrate}", termios.B115200)
            attrs[4] = speed  # ispeed
            attrs[5] = speed  # ospeed
            attrs[6][termios.VMIN] = 0
            attrs[6][termios.VTIME] = 0
            termios.tcsetattr(fd, termios.TCSANOW, attrs)
        except OSError as exc:
            os.close(fd)
            raise GtxTransportError(f"failed to configure termios on {self.port}: {exc}") from exc

        self._fd = fd

    def close(self) -> None:
        fd = self._fd
        self._fd = None
        if fd is not None:
            try:
                os.close(fd)
            except OSError:
                pass

    def drain_input(self) -> None:
        if self._fd is None:
            return
        try:
            if termios is not None:
                termios.tcflush(self._fd, termios.TCIFLUSH)
        except OSError:
            pass
        # Also drain any already-buffered bytes without blocking
        for _ in range(16):
            try:
                ready, _, _ = select.select([self._fd], [], [], 0.0)
                if not ready:
                    break
                chunk = os.read(self._fd, 4096)
                if not chunk:
                    break
            except (BlockingIOError, OSError):
                break

    def write_all(self, data: bytes, timeout: float = 1.0) -> None:
        if self._fd is None:
            raise GtxTransportError("serial port is closed")
        view = memoryview(data)
        sent = 0
        deadline = time.monotonic() + max(0.05, timeout)
        while sent < len(view):
            remain = deadline - time.monotonic()
            if remain <= 0:
                raise GtxTimeoutError(f"serial write timed out after {sent}/{len(view)} bytes")
            try:
                _, writable, errored = select.select([], [self._fd], [self._fd], min(remain, 0.25))
            except OSError as exc:
                raise GtxTransportError(f"serial write select failed: {exc}") from exc
            if errored:
                raise GtxTransportError("serial device error during write")
            if not writable:
                continue
            try:
                n = os.write(self._fd, view[sent:])
            except BlockingIOError:
                continue
            except OSError as exc:
                raise GtxTransportError(f"serial write failed: {exc}") from exc
            if n <= 0:
                raise GtxTransportError("serial device closed during write")
            sent += n

    def read_some(self, max_bytes: int, timeout: float) -> bytes:
        if self._fd is None:
            raise GtxTransportError("serial port is closed")
        if max_bytes <= 0:
            return b""
        deadline = time.monotonic() + max(0.0, timeout)
        while True:
            remain = deadline - time.monotonic()
            wait_s = max(0.0, remain)
            try:
                readable, _, errored = select.select([self._fd], [], [self._fd], wait_s)
            except OSError as exc:
                raise GtxTransportError(f"serial read select failed: {exc}") from exc
            if errored:
                raise GtxTransportError("serial device disconnected")
            if not readable:
                return b""
            try:
                chunk = os.read(self._fd, max_bytes)
            except BlockingIOError:
                if time.monotonic() >= deadline:
                    return b""
                continue
            except OSError as exc:
                raise GtxTransportError(f"serial read failed (USB disconnect?): {exc}") from exc
            if chunk == b"":
                # On POSIX ttyACM, EOF on a readable descriptor signals USB hangup/unplug.
                raise GtxTransportError("serial device disconnected (EOF)")
            return chunk


class PySerialTransport(SerialTransport):
    """Optional pyserial transport (recommended on Windows; disables DTR/RTS pre-open)."""

    def __init__(self, port: str, baudrate: int = 115200):
        self.port = port
        self.baudrate = baudrate
        self._ser = None

    @property
    def is_open(self) -> bool:
        return self._ser is not None and bool(self._ser.is_open)

    def open(self) -> None:
        if self.is_open:
            return
        try:
            import serial  # type: ignore[import-not-found]
        except ImportError as exc:
            raise GtxTransportError(
                "pyserial is required on Windows (pip install pyserial)"
            ) from exc

        try:
            ser = serial.Serial()
            ser.port = self.port
            ser.baudrate = self.baudrate
            ser.bytesize = serial.EIGHTBITS
            ser.parity = serial.PARITY_NONE
            ser.stopbits = serial.STOPBITS_ONE
            ser.xonxoff = False
            ser.rtscts = False
            ser.dsrdtr = False
            ser.timeout = 0.25
            ser.write_timeout = 1.0
            # On Windows, set DTR=False, RTS=False BEFORE open() so SetCommState uses
            # DTR_CONTROL_DISABLE / RTS_CONTROL_DISABLE and never resets the ESP32-P4.
            if os.name == "nt":
                ser.dtr = False
                ser.rts = False
            ser.open()
            self._ser = ser
        except Exception as exc:  # pragma: no cover - platform/driver dependent
            raise GtxTransportError(f"failed to open {self.port} via pyserial: {exc}") from exc

    def close(self) -> None:
        ser = self._ser
        self._ser = None
        if ser is not None:
            try:
                ser.close()
            except Exception:
                pass

    def drain_input(self) -> None:
        if not self.is_open:
            return
        try:
            self._ser.reset_input_buffer()
        except Exception:
            pass

    def write_all(self, data: bytes, timeout: float = 1.0) -> None:
        if not self.is_open:
            raise GtxTransportError("serial port is closed")
        try:
            self._ser.write_timeout = max(0.1, timeout)
            wrote = self._ser.write(data)
            if wrote != len(data):
                raise GtxTimeoutError(f"short serial write: {wrote}/{len(data)}")
            self._ser.flush()
        except GtxError:
            raise
        except Exception as exc:
            raise GtxTransportError(f"serial write failed: {exc}") from exc

    def read_some(self, max_bytes: int, timeout: float) -> bytes:
        if not self.is_open:
            raise GtxTransportError("serial port is closed")
        try:
            self._ser.timeout = max(0.01, timeout)
            waiting = getattr(self._ser, "in_waiting", 0) or 0
            to_read = min(max_bytes, waiting) if waiting > 0 else 1
            data = self._ser.read(to_read)
            if data and waiting > to_read and len(data) < max_bytes:
                extra = self._ser.read(min(max_bytes - len(data), waiting - to_read))
                data += extra
            return bytes(data)
        except Exception as exc:
            raise GtxTransportError(f"serial read failed: {exc}") from exc


def open_default_transport(port: str, backend: str = "auto") -> SerialTransport:
    """Create the appropriate SerialTransport for the current OS."""
    if backend == "posix" or (backend == "auto" and os.name == "posix" and termios is not None):
        return PosixSerialTransport(port)
    if backend in ("pyserial", "auto"):
        return PySerialTransport(port)
    raise ValueError(f"unknown serial backend: {backend}")


# ============================================================================
# 5. Safe Device Discovery (VID 0x303A / PID 0x1001 + HELLO Verification)
# ============================================================================


def _read_sysfs_hex(path: Path) -> Optional[int]:
    try:
        return int(path.read_text(encoding="ascii").strip(), 16)
    except (OSError, ValueError):
        return None


def _linux_usb_vid_pid(tty_name: str, sys_class_tty: Path = Path("/sys/class/tty")) -> Optional[Tuple[int, int]]:
    dev_link = sys_class_tty / tty_name / "device"
    if not dev_link.exists():
        return None
    cur = dev_link.resolve()
    for _ in range(6):
        vid_file = cur / "idVendor"
        pid_file = cur / "idProduct"
        if vid_file.is_file() and pid_file.is_file():
            vid = _read_sysfs_hex(vid_file)
            pid = _read_sysfs_hex(pid_file)
            if vid is not None and pid is not None:
                return (vid, pid)
        if cur.parent == cur:
            break
        cur = cur.parent
    return None


def enumerate_candidate_ports(
    *,
    vid: int = USB_VID,
    pid: int = USB_PID,
    sys_class_tty: Path = Path("/sys/class/tty"),
) -> List[str]:
    """Return serial ports matching Espressif USB-Serial-JTAG VID:PID without opening any port."""
    candidates: List[str] = []
    if os.name == "posix" and sys_class_tty.is_dir():
        entries = sorted(p.name for p in sys_class_tty.iterdir() if p.name.startswith(("ttyACM", "ttyUSB")))
        for name in entries:
            vp = _linux_usb_vid_pid(name, sys_class_tty=sys_class_tty)
            if vp == (vid, pid):
                candidates.append(f"/dev/{name}")
        return candidates

    # Fallback (Windows / macOS) using pyserial's list_ports if installed
    try:
        from serial.tools import list_ports  # type: ignore[import-not-found]
    except ImportError:
        return candidates

    for info in sorted(list_ports.comports(), key=lambda p: p.device):
        if info.vid == vid and info.pid == pid:
            candidates.append(info.device)
    return candidates


def probe_port(
    port: str,
    *,
    timeout: float = DISCOVER_TIMEOUT_S,
    backend: str = "auto",
    transport_factory: Optional[Callable[[str], SerialTransport]] = None,
) -> Optional[DiscoveredDevice]:
    """Safely probe one candidate port with HELLO 1, verify device=GhostTrap-Tab5, and send BYE."""
    factory = transport_factory or (lambda p: open_default_transport(p, backend=backend))
    transport = factory(port)
    try:
        transport.open()
    except GtxError:
        return None

    client = GtxClient(transport, timeout=timeout, retries=1)
    try:
        transport.drain_input()
        info = client.hello(PROTO_VER)
        if info.device != EXPECTED_DEVICE:
            return None
        try:
            client.bye()
        except GtxError:
            pass
        return DiscoveredDevice(port=port, hello=info)
    except GtxError:
        return None
    finally:
        transport.close()


def discover_devices(
    *,
    ports: Optional[Sequence[str]] = None,
    timeout: float = DISCOVER_TIMEOUT_S,
    backend: str = "auto",
    transport_factory: Optional[Callable[[str], SerialTransport]] = None,
) -> List[DiscoveredDevice]:
    """Enumerate VID 0x303A / PID 0x1001 ports and confirm GhostTrap-Tab5 via !GTX HELLO."""
    cand_ports = list(ports) if ports is not None else enumerate_candidate_ports()
    found: List[DiscoveredDevice] = []
    for port in cand_ports:
        dev = probe_port(
            port,
            timeout=timeout,
            backend=backend,
            transport_factory=transport_factory,
        )
        if dev is not None:
            found.append(dev)
    return found


# ============================================================================
# 6. Core !GTX Protocol v1 Client
# ============================================================================


class GtxClient:
    """Half-duplex !GTX Protocol v1/v2 client with magic resync, CRC-32 & bounded retries."""

    def __init__(
        self,
        transport: SerialTransport,
        *,
        timeout: float = DEFAULT_TIMEOUT_S,
        retries: int = DEFAULT_RETRIES,
        chunk_size: int = MAX_PAYLOAD,
        cancel_event: Optional[threading.Event] = None,
    ):
        self.transport = transport
        self.timeout = max(0.1, float(timeout))
        self.retries = max(0, int(retries))
        self.max_chunk = min(max(1, int(chunk_size)), MAX_PAYLOAD)
        self.cancel_event = cancel_event or threading.Event()
        self.proto_ver = PROTO_VER
        self._req_id = 0
        self._rx_buf = bytearray()

    def _next_req_id(self) -> int:
        self._req_id = (self._req_id + 1) & 0xFFFFFFFF
        if self._req_id == 0:
            self._req_id = 1
        return self._req_id

    def _read_frame(self, deadline: float, *, abort_on_cancel: bool = False) -> GtxFrame:
        """Scan stream for 'GTX\\x01' magic, discard preceding ASCII telemetry, verify CRC-32."""
        while True:
            # 1. Resync on 4-byte magic prefix 'GTX\x01'
            idx = self._rx_buf.find(MAGIC_BYTES)
            if idx < 0:
                # Keep at most 3 trailing bytes in case magic splits across reads
                if len(self._rx_buf) > 3:
                    del self._rx_buf[:-3]
            else:
                if idx > 0:
                    del self._rx_buf[:idx]
                if len(self._rx_buf) >= HEADER_SIZE:
                    _, proto_ver, msg_type_i, _, _, _, payload_len, _, _ = (
                        HEADER_STRUCT.unpack_from(self._rx_buf, 0)
                    )
                    # Reject accidental false-magic hits inside diagnostic noise
                    if (
                        proto_ver not in SUPPORTED_PROTO_VERS
                        or payload_len > MAX_PAYLOAD
                        or msg_type_i not in VALID_MSG_TYPES
                    ):
                        del self._rx_buf[:1]
                        continue

                    total_len = HEADER_SIZE + payload_len + CRC_SIZE
                    if len(self._rx_buf) >= total_len:
                        raw = bytes(self._rx_buf[:total_len])
                        del self._rx_buf[:total_len]
                        return decode_frame(raw)

            if abort_on_cancel and self.cancel_event.is_set():
                raise GtxCanceledError("canceled by user (Ctrl-C)")

            # 2. Need more bytes from transport
            remain = deadline - time.monotonic()
            if remain <= 0.0:
                raise GtxTimeoutError("timed out waiting for !GTX response frame")

            need = MAX_FRAME_SIZE
            if len(self._rx_buf) >= HEADER_SIZE and self._rx_buf[:4] == MAGIC_BYTES:
                payload_len = struct.unpack_from("<I", self._rx_buf, 12)[0]
                if payload_len <= MAX_PAYLOAD:
                    need = max(1, HEADER_SIZE + payload_len + CRC_SIZE - len(self._rx_buf))

            chunk = self.transport.read_some(need, timeout=min(remain, 0.25))
            if chunk:
                self._rx_buf.extend(chunk)

    def _request(
        self,
        cmd_body: str,
        *,
        expected_type: Optional[MsgType] = None,
        timeout: Optional[float] = None,
        retries: Optional[int] = None,
        abort_on_cancel: bool = False,
    ) -> GtxFrame:
        eff_timeout = self.timeout if timeout is None else max(0.1, float(timeout))
        eff_retries = self.retries if retries is None else max(0, int(retries))
        last_err: Optional[Exception] = None

        for attempt in range(eff_retries + 1):
            req_id = self._next_req_id()
            line_text = f"!GTX {req_id} {cmd_body}"
            line_bytes = line_text.encode("ascii")
            if len(line_bytes) > MAX_CMD_LINE:
                raise ValueError(f"command exceeds {MAX_CMD_LINE} bytes: {line_text!r}")

            self.transport.write_all(line_bytes + b"\n", timeout=min(eff_timeout, 2.0))
            deadline = time.monotonic() + eff_timeout

            try:
                while True:
                    frame = self._read_frame(deadline, abort_on_cancel=abort_on_cancel)
                    if frame.req_id != req_id:
                        # Firmware uses req_id=0 for line-too-long / malformed-prefix errors
                        if (
                            frame.msg_type == MsgType.ERROR
                            and frame.status == Status.BAD_REQ
                            and frame.req_id == 0
                        ):
                            reason = frame.payload.decode("utf-8", errors="replace")
                            raise GtxProtocolError(frame.status, reason, frame)
                        # Stale frame from an earlier timed-out request; keep waiting
                        continue

                    if frame.msg_type == MsgType.ERROR or frame.status != Status.OK:
                        reason = frame.payload.decode("utf-8", errors="replace")
                        if frame.status == Status.CANCELED:
                            raise GtxCanceledError(reason, frame)
                        raise GtxProtocolError(frame.status, reason, frame)

                    if expected_type is not None and frame.msg_type != expected_type:
                        raise GtxError(
                            f"unexpected msg_type {frame.msg_type.name}, expected {expected_type.name}"
                        )
                    return frame

            except (GtxTimeoutError, GtxCrcError) as exc:
                last_err = exc
                if attempt < eff_retries and not self.cancel_event.is_set():
                    self._rx_buf.clear()
                    self.transport.drain_input()
                    continue
                raise

        assert last_err is not None
        raise last_err

    # -- Protocol Commands ---------------------------------------------------

    def hello(self, proto_ver: int = PROTO_VER) -> HelloInfo:
        frame = self._request(f"HELLO {proto_ver}", expected_type=MsgType.HELLO)
        self.proto_ver = frame.proto_ver
        kv = parse_kv_payload(frame.payload)
        remote_max = int(kv.get("max_chunk", str(frame.arg1 or MAX_PAYLOAD)))
        if 1 <= remote_max <= MAX_PAYLOAD:
            self.max_chunk = min(self.max_chunk, remote_max)
        caps = tuple(c.strip() for c in kv.get("caps", "").split(",") if c.strip())
        return HelloInfo(
            proto=int(kv.get("proto", str(frame.arg0))),
            fw=kv.get("fw", ""),
            device=kv.get("device", ""),
            device_id=kv.get("id", ""),
            max_chunk=remote_max,
            caps=caps,
            flags=frame.flags,
            raw=kv,
        )

    def status(self) -> StatusInfo:
        frame = self._request("STATUS", expected_type=MsgType.STATUS)
        kv = parse_kv_payload(frame.payload)
        return StatusInfo(
            capture=(kv.get("capture", "0") == "1"),
            sd=(kv.get("sd", "0") == "1"),
            batt_pct=int(kv.get("batt_pct", "0")),
            batt_mv=int(kv.get("batt_mv", "0")),
            sessions=int(kv.get("sessions", str(frame.arg1))),
            epoch=int(kv.get("epoch", str(frame.arg0))),
            transfer=kv.get("transfer", "idle"),
            uptime_s=int(kv.get("uptime_s", "0")),
            flags=frame.flags,
            raw=kv,
        )

    def list_sessions(self) -> List[SessionSummary]:
        sessions: List[SessionSummary] = []
        cursor = 0
        while True:
            cmd = "LIST" if cursor == 0 else f"LIST {cursor}"
            frame = self._request(cmd, expected_type=MsgType.LIST)
            sessions.extend(parse_list_payload(frame.payload))
            if not frame.has_more:
                break
            next_cursor = frame.arg1
            if next_cursor <= cursor:
                raise GtxError(f"LIST pagination did not advance (cursor {cursor} -> {next_cursor})")
            cursor = next_cursor
        return sessions

    def session(self, session_id: str | int) -> SessionDetail:
        sid = normalize_session_id(session_id)
        frame = self._request(f"SESSION {sid}", expected_type=MsgType.SESSION)
        kv = parse_kv_payload(frame.payload)
        return SessionDetail(
            session_id=kv.get("id", sid),
            log_ver=kv.get("log_ver", "UNKNOWN"),
            start=kv.get("start", "-"),
            duration_s=int(kv.get("duration_s", "0")),
            findings=int(kv.get("findings", "0")),
            starred=int(kv.get("starred", "0")),
            status=kv.get("status", "damaged"),
            has_log=(kv.get("has_log", "0") == "1"),
            has_bak=(kv.get("has_bak", "0") == "1"),
            has_stars=(kv.get("has_stars", "0") == "1"),
            has_stars_bak=(kv.get("has_stars_bak", "0") == "1"),
            file_count=int(kv.get("file_count", str(frame.arg1))),
            total_bytes=int(kv.get("total_bytes", "0")),
            epoch=int(kv.get("epoch", str(frame.arg0))),
            raw=kv,
        )

    def files(self, session_id: str | int) -> List[FileEntry]:
        sid = normalize_session_id(session_id)
        entries: List[FileEntry] = []
        cursor = 0
        while True:
            cmd = f"FILES {sid}" if cursor == 0 else f"FILES {sid} {cursor}"
            frame = self._request(cmd, expected_type=MsgType.FILES)
            entries.extend(parse_files_payload(frame.payload))
            if not frame.has_more:
                break
            next_cursor = frame.arg1
            if next_cursor <= cursor:
                raise GtxError(f"FILES pagination did not advance (cursor {cursor} -> {next_cursor})")
            cursor = next_cursor
        return entries

    def root(self) -> List[FileEntry]:
        entries: List[FileEntry] = []
        cursor = 0
        while True:
            cmd = "ROOT" if cursor == 0 else f"ROOT {cursor}"
            frame = self._request(cmd, expected_type=MsgType.ROOT)
            entries.extend(parse_files_payload(frame.payload))
            if not frame.has_more:
                break
            next_cursor = frame.arg1
            if next_cursor <= cursor:
                raise GtxError(f"ROOT pagination did not advance (cursor {cursor} -> {next_cursor})")
            cursor = next_cursor
        return entries

    def read_chunk(
        self,
        file_id: str,
        offset: int,
        length: int,
        etag: Optional[str] = None,
    ) -> DataChunk:
        if offset < 0 or length < 0:
            raise ValueError("offset and length must be non-negative")
        cmd = f"READ {file_id} {offset} {length}"
        if etag:
            cmd += f" {etag}"
        frame = self._request(cmd, expected_type=MsgType.DATA)
        if frame.arg0 != offset:
            raise GtxError(f"DATA offset mismatch: requested {offset}, got {frame.arg0}")
        return DataChunk(
            offset=frame.arg0,
            file_size=frame.arg1,
            data=frame.payload,
            eof=frame.is_eof,
            flags=frame.flags,
        )

    def read_file_bytes(self, file_id: str) -> bytes:
        """Read an entire allowlisted file into memory over !GTX READ chunks."""
        out = bytearray()
        offset = 0
        while True:
            if self.cancel_event.is_set():
                self._abort_on_local_cancel()
            chunk = self.read_chunk(file_id, offset, self.max_chunk)
            if chunk.data:
                out.extend(chunk.data)
                offset += len(chunk.data)
            if chunk.eof:
                if offset != chunk.file_size:
                    raise GtxError(
                        f"EOF size mismatch for {file_id}: read {offset}, expected {chunk.file_size}"
                    )
                return bytes(out)
            if not chunk.data:
                raise GtxError(f"zero-byte non-EOF chunk for {file_id} at offset {offset}")

    def del_finding(
        self,
        session_id: str | int,
        elapsed_s: int,
        log_crc32: Optional[str] = None,
        *,
        timeout: float = DELETE_TIMEOUT_S,
    ) -> GtxFrame:
        """Request v2 single-finding delete (waits up to 45 s for local tap; NEVER auto-retries)."""
        sid = normalize_session_id(session_id)
        if isinstance(elapsed_s, bool) or not isinstance(elapsed_s, int):
            raise ValueError(f"elapsed_s must be an integer: {elapsed_s!r}")
        if elapsed_s < 0 or elapsed_s >= MAX_SESSION_PART_SEC:
            raise ValueError(f"elapsed_s out of range (0..{MAX_SESSION_PART_SEC - 1}): {elapsed_s}")

        if log_crc32 is None:
            log_bytes = self.read_file_bytes(f"S/{sid}/LOG.CSV")
            crc_hex = f"{crc32_ieee(log_bytes):08X}"
        else:
            crc_hex = str(log_crc32).strip()
            if len(crc_hex) != 8 or any(ch not in "0123456789ABCDEF" for ch in crc_hex):
                raise ValueError(
                    f"log_crc32 must be exact 8 uppercase hex digits [0-9A-F]{{8}}: {log_crc32!r}"
                )

        try:
            frame = self._request(
                f"DEL_FINDING {sid} {elapsed_s} {crc_hex}",
                expected_type=MsgType.ACK,
                timeout=max(0.1, float(timeout)),
                retries=0,  # Mutating command: NEVER auto-retry!
                abort_on_cancel=True,
            )
        except GtxCanceledError as exc:
            if exc.frame is None:
                try:
                    self.cancel()
                except GtxError:
                    pass
            raise

        # Strict v2 success contract: anything else is a spoofed/malformed reply.
        # Never retried (the mutation may or may not have happened on the device).
        if frame.proto_ver != PROTO_VER_V2:
            raise GtxError(f"DEL_FINDING ACK must be proto v2, got v{frame.proto_ver}")
        if frame.msg_type != MsgType.ACK:
            raise GtxError(f"DEL_FINDING reply must be ACK, got {frame.msg_type.name}")
        if frame.status != Status.OK:
            raise GtxError(f"DEL_FINDING ACK must have status OK, got {frame.status.name}")
        if frame.payload_len != 0 or len(frame.payload) != 0:
            raise GtxError(
                f"DEL_FINDING ACK must have empty payload, got {frame.payload_len} bytes"
            )
        if frame.arg0 != 0 or frame.arg1 != 0:
            raise GtxError(
                f"DEL_FINDING ACK must have arg0=0 arg1=0, got arg0={frame.arg0} arg1={frame.arg1}"
            )
        return frame

    def require_delete_v2(self, hello: HelloInfo) -> None:
        """Raise GtxError unless the negotiated session can safely issue DEL_FINDING.

        Requires: negotiated HELLO frame proto_ver == 2, HELLO payload proto == 2,
        device == EXPECTED_DEVICE, non-empty device id, and the exact capability
        token DELETE_V2.
        """
        if self.proto_ver != PROTO_VER_V2:
            raise GtxError(
                f"DEL_FINDING requires negotiated protocol v2 (HELLO frame was v{self.proto_ver})"
            )
        if hello.proto != PROTO_VER_V2:
            raise GtxError(f"DEL_FINDING requires HELLO proto=2, device reported proto={hello.proto}")
        if hello.device != EXPECTED_DEVICE:
            raise GtxError(f"unexpected device {hello.device!r}, expected {EXPECTED_DEVICE!r}")
        if not hello.device_id:
            raise GtxError("device did not report a device id in HELLO")
        if "DELETE_V2" not in hello.caps:
            raise GtxError(
                f"device does not advertise DELETE_V2 capability (caps={','.join(hello.caps)})"
            )

    def cancel(self) -> GtxFrame:
        return self._request("CANCEL", expected_type=MsgType.ACK, timeout=min(self.timeout, 1.5), retries=1)

    def bye(self) -> GtxFrame:
        try:
            return self._request("BYE", expected_type=MsgType.ACK, timeout=min(self.timeout, 1.5), retries=1)
        finally:
            self.proto_ver = PROTO_VER

    # -- High-Level Streaming Downloads --------------------------------------

    @staticmethod
    def _meta_path(dest: Path) -> Path:
        return dest.with_name(dest.name + ".gtxresume")

    @classmethod
    def _load_resume_meta(cls, dest: Path) -> dict:
        mp = cls._meta_path(dest)
        if not mp.is_file():
            return {}
        try:
            data = json.loads(mp.read_text(encoding="utf-8"))
            return data if isinstance(data, dict) else {}
        except (OSError, ValueError):
            return {}

    @classmethod
    def _save_resume_meta(cls, dest: Path, file_id: str, etag: Optional[str], size: Optional[int], mtime: Optional[int]) -> None:
        mp = cls._meta_path(dest)
        payload = {"file_id": file_id, "etag": etag, "size": size, "mtime": mtime}
        try:
            mp.write_text(json.dumps(payload), encoding="utf-8")
        except OSError:
            pass

    @classmethod
    def _clear_resume_meta(cls, dest: Path) -> None:
        mp = cls._meta_path(dest)
        try:
            if mp.exists():
                mp.unlink()
        except OSError:
            pass

    def _abort_on_local_cancel(self) -> None:
        try:
            self.cancel()
        except GtxError:
            pass
        raise GtxCanceledError("canceled by user (Ctrl-C)")

    def download_file(
        self,
        file_id: str,
        dest: Path | str,
        *,
        expected_size: Optional[int] = None,
        expected_etag: Optional[str] = None,
        mtime: Optional[int] = None,
        resume: bool = False,
        restart_on_stale: bool = True,
        chunk_size: Optional[int] = None,
        progress_cb: Optional[Callable[[int, int], None]] = None,
        refresh_meta_cb: Optional[Callable[[], Optional[FileEntry]]] = None,
    ) -> DownloadResult:
        """Stream a file to disk with optional --resume, ETag check, mtime preservation & Ctrl-C cancel."""
        dest_path = Path(dest)
        dest_path.parent.mkdir(parents=True, exist_ok=True)
        eff_chunk = min(self.max_chunk, chunk_size if chunk_size is not None else self.max_chunk)

        etag = expected_etag.upper() if expected_etag else None
        cur_expected_size = expected_size
        cur_mtime = mtime
        restarted_stale = False
        restarts = 0
        start_time = time.monotonic()

        # Check local partial file state when --resume is enabled
        offset = 0
        resumed_from = 0
        if resume and dest_path.is_file():
            sidecar = self._load_resume_meta(dest_path)
            if etag is None and sidecar.get("file_id") == file_id and sidecar.get("etag"):
                etag = str(sidecar["etag"]).upper()
            local_size = dest_path.stat().st_size
            if cur_expected_size is not None and local_size > cur_expected_size:
                # Local file is larger than remote file -> restart cleanly
                offset = 0
            else:
                offset = local_size
                resumed_from = local_size

        # Fast-path check if already at expected_size (verifies ETag / EOF with 0-byte READ)
        if resume and cur_expected_size is not None and offset == cur_expected_size and dest_path.is_file():
            try:
                probe = self.read_chunk(file_id, offset, 0, etag=etag)
                if probe.eof and probe.file_size == offset:
                    self._clear_resume_meta(dest_path)
                    if cur_mtime and cur_mtime > 0:
                        os.utime(dest_path, (cur_mtime, cur_mtime))
                    return DownloadResult(
                        file_id=file_id,
                        dest=dest_path,
                        file_size=probe.file_size,
                        bytes_transferred=0,
                        elapsed_s=time.monotonic() - start_time,
                        skipped=True,
                        resumed_from=offset,
                        restarted_stale=False,
                        etag=etag,
                    )
            except GtxProtocolError as exc:
                if exc.status in (Status.STALE, Status.BAD_RANGE) and restart_on_stale:
                    if exc.status == Status.STALE and exc.frame and exc.frame.arg1 == 0:
                        raise
                    restarted_stale = True
                    restarts += 1
                    offset = 0
                    resumed_from = 0
                    if refresh_meta_cb is not None:
                        refreshed = refresh_meta_cb()
                        if refreshed is not None:
                            etag = refreshed.etag
                            cur_expected_size = refreshed.size
                            cur_mtime = refreshed.mtime
                    elif exc.status == Status.STALE and exc.frame and exc.frame.arg1:
                        etag = format_etag(exc.frame.arg1)
                        cur_expected_size = None
                else:
                    raise

        bytes_transferred = 0
        final_file_size = cur_expected_size or 0

        while True:
            mode = "r+b" if (offset > 0 and dest_path.is_file()) else "wb"
            self._save_resume_meta(dest_path, file_id, etag, cur_expected_size, cur_mtime)

            restart_needed = False
            with open(dest_path, mode) as fp:
                if offset > 0:
                    fp.seek(offset)
                    fp.truncate(offset)

                while True:
                    if self.cancel_event.is_set():
                        fp.flush()
                        self._abort_on_local_cancel()

                    try:
                        chunk = self.read_chunk(file_id, offset, eff_chunk, etag=etag)
                    except GtxProtocolError as exc:
                        if exc.status in (Status.STALE, Status.BAD_RANGE) and restart_on_stale and restarts < 1:
                            if exc.status == Status.STALE and exc.frame and exc.frame.arg1 == 0:
                                raise  # File was deleted from card
                            restarted_stale = True
                            restarts += 1
                            offset = 0
                            resumed_from = 0
                            if refresh_meta_cb is not None:
                                refreshed = refresh_meta_cb()
                                if refreshed is not None:
                                    etag = refreshed.etag
                                    cur_expected_size = refreshed.size
                                    cur_mtime = refreshed.mtime
                            elif exc.status == Status.STALE and exc.frame and exc.frame.arg1:
                                etag = format_etag(exc.frame.arg1)
                                cur_expected_size = None
                            else:
                                cur_expected_size = None
                            restart_needed = True
                            break
                        raise

                    final_file_size = chunk.file_size
                    if chunk.data:
                        fp.write(chunk.data)
                        offset += len(chunk.data)
                        bytes_transferred += len(chunk.data)
                    if progress_cb is not None:
                        progress_cb(offset, final_file_size)

                    if chunk.eof:
                        if offset != final_file_size:
                            raise GtxError(
                                f"EOF size mismatch for {file_id}: wrote {offset}, device reported {final_file_size}"
                            )
                        break

                    if not chunk.data:
                        raise GtxError(f"zero-byte non-EOF chunk for {file_id} at offset {offset}")

                fp.flush()

            if restart_needed:
                continue
            break

        self._clear_resume_meta(dest_path)
        if cur_mtime and cur_mtime > 0:
            try:
                os.utime(dest_path, (cur_mtime, cur_mtime))
            except OSError:
                pass

        return DownloadResult(
            file_id=file_id,
            dest=dest_path,
            file_size=final_file_size,
            bytes_transferred=bytes_transferred,
            elapsed_s=time.monotonic() - start_time,
            skipped=False,
            resumed_from=resumed_from,
            restarted_stale=restarted_stale,
            etag=etag,
        )

    def download_session(
        self,
        session_id: str | int,
        out_dir: Path | str,
        *,
        resume: bool = False,
        restart_on_stale: bool = True,
        progress_cb: Optional[Callable[[FileEntry, int, int], None]] = None,
    ) -> List[DownloadResult]:
        """Download every file in a session preserving GT/<id8>/... structure and mtimes."""
        sid = normalize_session_id(session_id)
        base = Path(out_dir)
        entries = self.files(sid)
        results: List[DownloadResult] = []

        for entry in entries:
            if self.cancel_event.is_set():
                self._abort_on_local_cancel()
            dest = base / entry.rel_path

            def _refresh(target_fid: str = entry.file_id) -> Optional[FileEntry]:
                for fresh in self.files(sid):
                    if fresh.file_id == target_fid:
                        return fresh
                return None

            cb = (lambda done, total, e=entry: progress_cb(e, done, total)) if progress_cb else None
            res = self.download_file(
                entry.file_id,
                dest,
                expected_size=entry.size,
                expected_etag=entry.etag,
                mtime=entry.mtime,
                resume=resume,
                restart_on_stale=restart_on_stale,
                progress_cb=cb,
                refresh_meta_cb=_refresh,
            )
            results.append(res)
        return results

    def download_root(
        self,
        out_dir: Path | str,
        *,
        resume: bool = False,
        restart_on_stale: bool = True,
        progress_cb: Optional[Callable[[FileEntry, int, int], None]] = None,
    ) -> List[DownloadResult]:
        """Download all root-level EVP_*.WAV / EVID_*.BMP files preserving mtimes."""
        base = Path(out_dir)
        entries = self.root()
        results: List[DownloadResult] = []

        for entry in entries:
            if self.cancel_event.is_set():
                self._abort_on_local_cancel()
            dest = base / entry.rel_path

            def _refresh(target_fid: str = entry.file_id) -> Optional[FileEntry]:
                for fresh in self.root():
                    if fresh.file_id == target_fid:
                        return fresh
                return None

            cb = (lambda done, total, e=entry: progress_cb(e, done, total)) if progress_cb else None
            res = self.download_file(
                entry.file_id,
                dest,
                expected_size=entry.size,
                expected_etag=entry.etag,
                mtime=entry.mtime,
                resume=resume,
                restart_on_stale=restart_on_stale,
                progress_cb=cb,
                refresh_meta_cb=_refresh,
            )
            results.append(res)
        return results

    def download_all(
        self,
        out_dir: Path | str,
        *,
        resume: bool = False,
        include_root: bool = True,
        restart_on_stale: bool = True,
        progress_cb: Optional[Callable[[FileEntry, int, int], None]] = None,
    ) -> List[DownloadResult]:
        """Download all sessions (and optionally root evidence files) into out_dir."""
        results: List[DownloadResult] = []
        for sess in self.list_sessions():
            results.extend(
                self.download_session(
                    sess.session_id,
                    out_dir,
                    resume=resume,
                    restart_on_stale=restart_on_stale,
                    progress_cb=progress_cb,
                )
            )
        if include_root:
            results.extend(
                self.download_root(
                    out_dir,
                    resume=resume,
                    restart_on_stale=restart_on_stale,
                    progress_cb=progress_cb,
                )
            )
        return results


# ============================================================================
# 7. CLI Interface
# ============================================================================


def _resolve_port(port: Optional[str], backend: str, timeout: float) -> str:
    if port:
        return port
    devices = discover_devices(timeout=min(timeout, DISCOVER_TIMEOUT_S), backend=backend)
    if not devices:
        raise GtxError(
            "No GhostTrap-Tab5 device found (VID 0x303A / PID 0x1001). "
            "Check the USB-C cable or specify --port."
        )
    return devices[0].port


def _lookup_file_meta(client: GtxClient, file_id: str) -> Optional[FileEntry]:
    """Best-effort lookup of (size, mtime, etag) so CLI `get` preserves mtime & validates ETag."""
    try:
        if file_id.startswith("R/"):
            for entry in client.root():
                if entry.file_id == file_id:
                    return entry
        elif file_id.startswith("S/") and len(file_id) >= 12:
            sid = file_id[2:10]
            for entry in client.files(sid):
                if entry.file_id == file_id:
                    return entry
    except GtxError:
        pass
    return None


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fp:
        for blk in iter(lambda: fp.read(65536), b""):
            h.update(blk)
    return h.hexdigest()


def _install_sigint_handler(cancel_event: threading.Event):
    prev = signal.getsignal(signal.SIGINT)

    def _handler(_signum, _frame):
        cancel_event.set()

    signal.signal(signal.SIGINT, _handler)
    return prev


def _print_download_summary(results: Sequence[DownloadResult], elapsed_s: float) -> None:
    total_files = len(results)
    skipped = sum(1 for r in results if r.skipped)
    transferred = sum(r.bytes_transferred for r in results)
    total_size = sum(r.file_size for r in results)
    kbps = (transferred / 1024.0) / elapsed_s if elapsed_s > 0 and transferred > 0 else 0.0
    print(
        f"Done: {total_files} file(s) ({skipped} skipped, {total_size} B total, "
        f"{transferred} B transferred in {elapsed_s:.2f}s, {kbps:.1f} KB/s)"
    )


def _run_benchmark(client: GtxClient, file_id: Optional[str], target_bytes: int) -> dict:
    """Measure sustained !GTX USB transfer throughput with full CRC-32 verification."""
    chosen: Optional[FileEntry] = None
    if file_id:
        chosen = _lookup_file_meta(client, file_id)
        if chosen is None:
            probe = client.read_chunk(file_id, 0, 1)
            chosen = FileEntry(file_id, file_id, probe.file_size, 0, "", "file")
    else:
        candidates: List[FileEntry] = []
        for sess in client.list_sessions()[:5]:
            candidates.extend(client.files(sess.session_id))
        candidates.extend(client.root())
        non_empty = [c for c in candidates if c.size > 0]
        if not non_empty:
            raise GtxError("No non-empty files found on Tab5 SD card to benchmark")
        chosen = max(non_empty, key=lambda e: e.size)

    assert chosen is not None
    if chosen.size == 0:
        raise GtxError(f"Selected benchmark file {chosen.file_id} is 0 bytes")

    etag = chosen.etag or None
    chunk_sz = client.max_chunk
    total_bytes = 0
    chunks = 0
    t0 = time.monotonic()

    while total_bytes < target_bytes:
        offset = 0
        while offset < chosen.size and total_bytes < target_bytes:
            if client.cancel_event.is_set():
                client._abort_on_local_cancel()
            chunk = client.read_chunk(chosen.file_id, offset, chunk_sz, etag=etag)
            chunks += 1
            total_bytes += len(chunk.data)
            offset += len(chunk.data)
            if chunk.eof or not chunk.data:
                break
        if chosen.size >= target_bytes:
            break

    elapsed = time.monotonic() - t0
    kbps = (total_bytes / 1024.0) / elapsed if elapsed > 0 else 0.0
    avg_ms = (elapsed * 1000.0) / chunks if chunks > 0 else 0.0
    return {
        "file_id": chosen.file_id,
        "file_size": chosen.size,
        "bytes_transferred": total_bytes,
        "chunks": chunks,
        "chunk_size": chunk_sz,
        "elapsed_s": round(elapsed, 4),
        "throughput_kbps": round(kbps, 2),
        "avg_chunk_ms": round(avg_ms, 3),
    }


def build_arg_parser() -> argparse.ArgumentParser:
    # Shared global options accepted either before or after the subcommand
    common_sub = argparse.ArgumentParser(add_help=False)
    common_sub.add_argument("--port", default=argparse.SUPPRESS, help="Explicit serial device (e.g. /dev/ttyACM1 or COM7)")
    common_sub.add_argument("--backend", choices=("auto", "posix", "pyserial"), default=argparse.SUPPRESS)
    common_sub.add_argument("--timeout", type=float, default=argparse.SUPPRESS, help="Per-command timeout in seconds")
    common_sub.add_argument("--retries", type=int, default=argparse.SUPPRESS, help="Max retries on CRC/timeout")
    common_sub.add_argument("--chunk-size", type=int, default=argparse.SUPPRESS, help="Max READ chunk size (1..4096)")
    common_sub.add_argument("--json", action="store_true", default=argparse.SUPPRESS, help="Emit JSON output where applicable")

    p = argparse.ArgumentParser(
        prog="ghosttrap_usb_client.py",
        description="Ghost Trap Tab5 USB companion client (!GTX Protocol v1/v2)",
    )
    p.add_argument("--port", default=None, help="Explicit serial device (e.g. /dev/ttyACM1 or COM7)")
    p.add_argument("--backend", choices=("auto", "posix", "pyserial"), default="auto")
    p.add_argument("--timeout", type=float, default=None, help="Per-command timeout in seconds (default: 3s, 45s for del-finding)")
    p.add_argument("--retries", type=int, default=DEFAULT_RETRIES, help="Max retries on CRC/timeout (del-finding always uses 0)")
    p.add_argument("--chunk-size", type=int, default=MAX_PAYLOAD, help="Max READ chunk size (1..4096)")
    p.add_argument("--json", action="store_true", default=False, help="Emit JSON output where applicable")

    sub = p.add_subparsers(dest="command", required=True)

    sub.add_parser("discover", parents=[common_sub], help="Safely discover GhostTrap-Tab5 USB serial devices")
    ph = sub.add_parser("hello", parents=[common_sub], help="Handshake and print device capabilities")
    ph.add_argument("--proto", type=int, default=PROTO_VER, help="Protocol version to negotiate (1 or 2, default: 1)")
    sub.add_parser("status", parents=[common_sub], help="Print live Tab5 capture/SD/battery/epoch status")
    sub.add_parser("list", parents=[common_sub], help="List all saved Ghost Trap sessions")

    ps = sub.add_parser("session", parents=[common_sub], help="Show detailed metadata for one session")
    ps.add_argument("id", help="Session ID (e.g. 7 or 00000007)")

    pf = sub.add_parser("files", parents=[common_sub], help="List all files inside one session")
    pf.add_argument("id", help="Session ID (e.g. 7 or 00000007)")

    sub.add_parser("root", parents=[common_sub], help="List root-level EVP_*.WAV and EVID_*.BMP files")

    pg = sub.add_parser("get", parents=[common_sub], help="Download a single allowlisted file_id")
    pg.add_argument("file_id", help="Allowlisted file_id (e.g. S/00000007/LOG.CSV or R/EVP_1.WAV)")
    pg.add_argument("dest", help="Destination local file path")
    pg.add_argument("--resume", action="store_true", help="Resume from existing partial file")
    pg.add_argument("--etag", help="Optional 8-char hex ETag to enforce")
    pg.add_argument("--strict-etag", action="store_true", help="Fail instead of restarting on STALE")

    pds = sub.add_parser("download-session", parents=[common_sub], help="Download all files in a session")
    pds.add_argument("id", help="Session ID (e.g. 7 or 00000007)")
    pds.add_argument("out_dir", help="Output archive directory")
    pds.add_argument("--resume", action="store_true", help="Skip complete files and resume partial ones")

    pda = sub.add_parser("download-all", parents=[common_sub], help="Download all sessions (and root evidence)")
    pda.add_argument("out_dir", help="Output archive directory")
    pda.add_argument("--resume", action="store_true", help="Skip complete files and resume partial ones")
    pda.add_argument("--no-root", action="store_true", help="Skip root EVP/EVID evidence files")

    pdr = sub.add_parser("download-root", parents=[common_sub], help="Download all root EVP/EVID evidence files")
    pdr.add_argument("out_dir", help="Output directory")
    pdr.add_argument("--resume", action="store_true", help="Skip complete files and resume partial ones")

    pb = sub.add_parser("benchmark", parents=[common_sub], help="Measure real USB transfer throughput (KB/s)")
    pb.add_argument("--file", dest="file_id", help="Specific file_id to read (default: largest file on card)")
    pb.add_argument("--bytes", type=int, default=262144, help="Minimum bytes to stream (default: 262144)")

    pdf = sub.add_parser(
        "del-finding",
        parents=[common_sub],
        help="Delete one finding via protocol v2 (requires local confirmation on Tab5)",
    )
    pdf.add_argument("hunt", help="8-digit hunt ID (e.g. 00000001 or 1)")
    pdf.add_argument("elapsed_s", type=int, help="Finding elapsed time in seconds (0..28799)")
    pdf.add_argument(
        "--crc",
        default=None,
        help="Exact 8-char uppercase hex IEEE 802.3 CRC-32 of LOG.CSV (computed if omitted)",
    )

    return p


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    base_timeout = DEFAULT_TIMEOUT_S if args.timeout is None else float(args.timeout)

    if args.command == "discover":
        ports = [args.port] if args.port else None
        devices = discover_devices(ports=ports, timeout=min(base_timeout, DISCOVER_TIMEOUT_S), backend=args.backend)
        if args.json:
            print(json.dumps([{"port": d.port, "hello": asdict(d.hello)} for d in devices], indent=2))
        elif not devices:
            print("No GhostTrap-Tab5 devices found.")
        else:
            for d in devices:
                print(
                    f"{d.port}\t{d.hello.device}\tid={d.hello.device_id}\tfw={d.hello.fw}\t"
                    f"proto={d.hello.proto}\tmax_chunk={d.hello.max_chunk}\t"
                    f"sd={int(d.hello.sd_mounted)}\tcapture={int(d.hello.capture_active)}"
                )
        return 0 if devices else 1

    cancel_event = threading.Event()
    prev_sigint = _install_sigint_handler(cancel_event)
    transport: Optional[SerialTransport] = None

    try:
        port = _resolve_port(args.port, args.backend, base_timeout)
        transport = open_default_transport(port, backend=args.backend)
        transport.open()
        transport.drain_input()
        client = GtxClient(
            transport,
            timeout=base_timeout,
            retries=args.retries,
            chunk_size=args.chunk_size,
            cancel_event=cancel_event,
        )

        target_proto = (
            args.proto
            if args.command == "hello"
            else (PROTO_VER_V2 if args.command == "del-finding" else PROTO_VER)
        )
        hello = client.hello(target_proto)
        if hello.device != EXPECTED_DEVICE:
            raise GtxError(f"unexpected device on {port}: {hello.device!r}")

        try:
            if args.command == "hello":
                if args.json:
                    print(json.dumps(asdict(hello), indent=2))
                else:
                    print(
                        f"device={hello.device} id={hello.device_id} fw={hello.fw} "
                        f"proto={hello.proto} max_chunk={hello.max_chunk} "
                        f"caps={','.join(hello.caps)} sd={int(hello.sd_mounted)} "
                        f"capture={int(hello.capture_active)}"
                    )

            elif args.command == "status":
                st = client.status()
                if args.json:
                    print(json.dumps(asdict(st), indent=2))
                else:
                    print(
                        f"capture={int(st.capture)} sd={int(st.sd)} batt={st.batt_pct}% ({st.batt_mv} mV) "
                        f"sessions={st.sessions} epoch={st.epoch} transfer={st.transfer} uptime={st.uptime_s}s"
                    )

            elif args.command == "list":
                rows = client.list_sessions()
                if args.json:
                    print(json.dumps([asdict(r) for r in rows], indent=2))
                elif not rows:
                    print("No sessions on SD card.")
                else:
                    print(f"{'SESSION':<10} {'VER':<7} {'START':<20} {'DUR':>6} {'FIND':>5} {'STAR':>5} {'STATUS':<12} {'BYTES':>10}")
                    for r in rows:
                        print(
                            f"{r.session_id:<10} {r.log_ver:<7} {r.start:<20} {r.duration_s:>5}s "
                            f"{r.findings:>5} {r.starred:>5} {r.status:<12} {r.total_bytes:>10}"
                        )

            elif args.command == "session":
                meta = client.session(args.id)
                if args.json:
                    print(json.dumps(asdict(meta), indent=2))
                else:
                    for k, v in meta.raw.items():
                        print(f"{k}={v}")

            elif args.command == "files":
                entries = client.files(args.id)
                if args.json:
                    print(json.dumps([asdict(e) for e in entries], indent=2))
                elif not entries:
                    print("No files in session.")
                else:
                    print(f"{'FILE_ID':<32} {'SIZE':>10} {'ETAG':<10} {'KIND':<12} {'REL_PATH'}")
                    for e in entries:
                        print(f"{e.file_id:<32} {e.size:>10} {e.etag:<10} {e.kind:<12} {e.rel_path}")

            elif args.command == "root":
                entries = client.root()
                if args.json:
                    print(json.dumps([asdict(e) for e in entries], indent=2))
                elif not entries:
                    print("No root evidence files on SD card.")
                else:
                    print(f"{'FILE_ID':<36} {'SIZE':>10} {'ETAG':<10} {'KIND':<12}")
                    for e in entries:
                        print(f"{e.file_id:<36} {e.size:>10} {e.etag:<10} {e.kind:<12}")

            elif args.command == "get":
                meta = _lookup_file_meta(client, args.file_id)
                expected_etag = args.etag.upper() if args.etag else (meta.etag if meta else None)
                expected_size = meta.size if meta else None
                mtime = meta.mtime if meta else None
                res = client.download_file(
                    args.file_id,
                    Path(args.dest),
                    expected_size=expected_size,
                    expected_etag=expected_etag,
                    mtime=mtime,
                    resume=args.resume,
                    restart_on_stale=(not args.strict_etag),
                    refresh_meta_cb=(lambda: _lookup_file_meta(client, args.file_id)),
                )
                digest = _sha256_file(res.dest)
                if args.json:
                    out = asdict(res)
                    out["dest"] = str(res.dest)
                    out["sha256"] = digest
                    out["throughput_kbps"] = round(res.throughput_kbps, 2)
                    print(json.dumps(out, indent=2))
                else:
                    note = "skipped (already complete)" if res.skipped else (
                        f"{res.bytes_transferred} B in {res.elapsed_s:.2f}s ({res.throughput_kbps:.1f} KB/s)"
                    )
                    print(f"Saved {res.file_id} -> {res.dest} ({res.file_size} B, {note}, sha256={digest[:16]}...)")

            elif args.command == "download-session":
                t0 = time.monotonic()
                results = client.download_session(args.id, Path(args.out_dir), resume=args.resume)
                _print_download_summary(results, time.monotonic() - t0)

            elif args.command == "download-root":
                t0 = time.monotonic()
                results = client.download_root(Path(args.out_dir), resume=args.resume)
                _print_download_summary(results, time.monotonic() - t0)

            elif args.command == "download-all":
                t0 = time.monotonic()
                results = client.download_all(
                    Path(args.out_dir),
                    resume=args.resume,
                    include_root=(not args.no_root),
                )
                _print_download_summary(results, time.monotonic() - t0)

            elif args.command == "benchmark":
                stats = _run_benchmark(client, args.file_id, args.bytes)
                if args.json:
                    print(json.dumps(stats, indent=2))
                else:
                    print(
                        f"Benchmark {stats['file_id']} ({stats['file_size']} B): "
                        f"{stats['bytes_transferred']} B in {stats['elapsed_s']:.3f}s "
                        f"({stats['chunks']} chunks @ {stats['avg_chunk_ms']:.2f} ms/chunk) "
                        f"=> {stats['throughput_kbps']:.1f} KB/s"
                    )

            elif args.command == "del-finding":
                # Validate capabilities BEFORE reading LOG.CSV or sending DEL_FINDING.
                client.require_delete_v2(hello)
                sid = normalize_session_id(args.hunt)
                crc_hex = args.crc
                if crc_hex is None:
                    log_bytes = client.read_file_bytes(f"S/{sid}/LOG.CSV")
                    crc_hex = f"{crc32_ieee(log_bytes):08X}"
                del_timeout = DELETE_TIMEOUT_S if args.timeout is None else float(args.timeout)
                if not args.json:
                    print(
                        f"Requesting deletion of Hunt #{sid} at {args.elapsed_s}s "
                        f"(LOG.CSV CRC={crc_hex}); tap 'Delete finding' on Tab5 within 30s...",
                        file=sys.stderr,
                    )
                frame = client.del_finding(sid, args.elapsed_s, crc_hex, timeout=del_timeout)
                out = {
                    "hunt": sid,
                    "elapsed_s": args.elapsed_s,
                    "log_crc32": crc_hex,
                    "proto_ver": frame.proto_ver,
                    "status": frame.status.name,
                }
                if args.json:
                    print(json.dumps(out, indent=2))
                else:
                    print(f"Deleted finding: Hunt #{sid} @ {args.elapsed_s}s (proto=v{frame.proto_ver})")
        finally:
            try:
                client.bye()
            except GtxError:
                pass
        return 0

    except GtxCanceledError as exc:
        print(f"Canceled: {exc}", file=sys.stderr)
        return 130
    except GtxError as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 2
    finally:
        signal.signal(signal.SIGINT, prev_sigint)
        if transport is not None:
            transport.close()


if __name__ == "__main__":
    raise SystemExit(main())
