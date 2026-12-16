#!/usr/bin/env python3
"""
Automated unit & protocol-contract tests for tools/ghosttrap_usb_client.py
and docs/ghosttrap-usb-protocol.md.
"""

from __future__ import annotations

import hashlib
import os
import re
import struct
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from typing import Dict, List, Optional, Tuple

REPO_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import ghosttrap_usb_client as gtx  # noqa: E402


# ============================================================================
# In-Memory Mock Ghost Trap Tab5 Serial Transport
# ============================================================================


class MockTab5Transport(gtx.SerialTransport):
    """Deterministic in-memory !GTX v1 device emulator with fault injection."""

    def __init__(
        self,
        *,
        device_name: str = "GhostTrap-Tab5",
        fw_version: str = "1.1.0",
        device_id: str = "TAB5-AABBCCDDEEFF",
        sd_mounted: bool = True,
        capture_active: bool = False,
        storage_epoch: int = 1,
        read_fragment_sizes: Optional[List[int]] = None,
        leading_noise: bytes = b"",
        page_limit: int = 4096,
    ):
        self.device_name = device_name
        self.fw_version = fw_version
        self.device_id = device_id
        self.sd_mounted = sd_mounted
        self.capture_active = capture_active
        self.storage_epoch = storage_epoch
        self.read_fragment_sizes = list(read_fragment_sizes or [])
        self.page_limit = page_limit

        self._open = False
        self._rx_queue = bytearray(leading_noise)
        self._tx_line_buf = bytearray()
        self._frag_idx = 0
        self.commands_received: List[str] = []

        # Virtual SD contents:
        # sessions: sid8 -> dict(log_ver, start, duration_s, findings, starred, status, has_bak, ...)
        self.sessions: Dict[str, dict] = {}
        # files: file_id -> dict(rel_path, data: bytes, mtime: int, kind: str)
        self.files: Dict[str, dict] = {}

        # Fault injection knobs
        self.proto_ver: int = 1
        self.del_finding_behavior: str = "ack"  # "ack", "canceled", "stale", "busy", "drop"
        self.corrupt_next_frames: int = 0
        self.drop_next_frames: int = 0
        self.disconnect_on_read_call: Optional[int] = None
        self.disconnect_after_bytes: Optional[int] = None
        self.ui_cancel_on_read_call: Optional[int] = None
        self.mutate_file_on_read_call: Optional[Tuple[int, str, bytes]] = None
        self.inject_noise_before_next_frame: bytes = b""
        self.raw_override_responses: List[bytes] = []
        # DEL_FINDING success-reply spoofing: keys proto_ver/msg_type/arg0/arg1/payload
        self.del_finding_ack_override: Optional[dict] = None
        # HELLO spoofing knobs (None = honest behaviour)
        self.hello_caps_override: Optional[str] = None
        self.hello_payload_proto_override: Optional[int] = None
        self.hello_frame_proto_override: Optional[int] = None
        self._read_cmd_count: int = 0
        self._bytes_delivered: int = 0

    @property
    def is_open(self) -> bool:
        return self._open

    def open(self) -> None:
        self._open = True

    def close(self) -> None:
        self._open = False

    def drain_input(self) -> None:
        # Preserve intentionally injected leading noise if pre-HELLO resync is being tested
        pass

    def _dev_flags(self, extra: int = 0) -> int:
        f = extra
        if self.capture_active:
            f |= gtx.FLAG_CAPTURE_ACTIVE
        if self.sd_mounted:
            f |= gtx.FLAG_SD_MOUNTED
        return f

    def _file_etag(self, file_id: str) -> str:
        entry = self.files[file_id]
        val = gtx.compute_etag(self.storage_epoch, len(entry["data"]), entry["mtime"], file_id)
        return gtx.format_etag(val)

    def _enqueue_frame(self, frame: bytes) -> None:
        if self.drop_next_frames > 0:
            self.drop_next_frames -= 1
            return
        if self.corrupt_next_frames > 0:
            self.corrupt_next_frames -= 1
            bad = bytearray(frame)
            bad[-1] ^= 0xFF
            frame = bytes(bad)
        if self.inject_noise_before_next_frame:
            self._rx_queue.extend(self.inject_noise_before_next_frame)
            self.inject_noise_before_next_frame = b""
        self._rx_queue.extend(frame)

    def _send_error(
        self,
        req_id: int,
        status: gtx.Status,
        reason: str,
        arg0: int = 0,
        arg1: int = 0,
        *,
        proto_ver: Optional[int] = None,
    ) -> None:
        payload = f"{status.name}: {reason}".encode("ascii")
        pv = self.proto_ver if proto_ver is None else proto_ver
        self._enqueue_frame(
            gtx.encode_frame(gtx.MsgType.ERROR, status, self._dev_flags(), req_id, arg0, arg1, payload, proto_ver=pv)
        )

    def _handle_command(self, line: str) -> None:
        self.commands_received.append(line)
        if self.raw_override_responses:
            self._rx_queue.extend(self.raw_override_responses.pop(0))
            return

        toks = line.split()
        if not toks or toks[0] != "!GTX":
            return
        idx = 1
        req_id = 0
        if idx < len(toks) and toks[idx].isdigit():
            req_id = int(toks[idx], 10)
            idx += 1
        if idx >= len(toks):
            self._send_error(req_id, gtx.Status.BAD_REQ, "missing command")
            return
        cmd = toks[idx]
        args = toks[idx + 1 :]

        if cmd == "HELLO":
            if len(args) > 1:
                self._send_error(req_id, gtx.Status.BAD_REQ, "HELLO takes 0 or 1 arg")
                return
            if not args:
                ver = 1
            elif args[0].isdigit():
                ver = int(args[0])
            else:
                self._send_error(req_id, gtx.Status.UNSUPPORTED_VER, "supported proto=1,2", 2, 0)
                return
            if ver not in (1, 2):
                self._send_error(req_id, gtx.Status.UNSUPPORTED_VER, "supported proto=1,2", 2, ver)
                return
            self.proto_ver = ver
            caps = (
                "RESUME,PAGINATE,CRC32,DELETE_V2"
                if ver == 2
                else "READONLY,RESUME,PAGINATE,CRC32,DELETE_V2"
            )
            if self.hello_caps_override is not None:
                caps = self.hello_caps_override
            payload_proto = ver if self.hello_payload_proto_override is None else self.hello_payload_proto_override
            frame_proto = ver if self.hello_frame_proto_override is None else self.hello_frame_proto_override
            self.proto_ver = frame_proto
            payload = (
                f"proto={payload_proto}\nfw={self.fw_version}\ndevice={self.device_name}\n"
                f"id={self.device_id}\nmax_chunk=4096\n"
                f"caps={caps}\n"
            ).encode("ascii")
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.HELLO, gtx.Status.OK, self._dev_flags(), req_id, payload_proto, 4096, payload,
                    proto_ver=frame_proto,
                )
            )
            return

        if cmd == "STATUS":
            payload = (
                f"capture={int(self.capture_active)}\nsd={int(self.sd_mounted)}\n"
                f"batt_pct=88\nbatt_mv=8150\nsessions={len(self.sessions) if self.sd_mounted else 0}\n"
                f"epoch={self.storage_epoch}\ntransfer=idle\nuptime_s=321\n"
            ).encode("ascii")
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.STATUS,
                    gtx.Status.OK,
                    self._dev_flags(),
                    req_id,
                    self.storage_epoch,
                    len(self.sessions) if self.sd_mounted else 0,
                    payload,
                    proto_ver=self.proto_ver,
                )
            )
            return

        if cmd == "CANCEL":
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.ACK, gtx.Status.OK, self._dev_flags(), req_id, 0, 0, b"", proto_ver=self.proto_ver
                )
            )
            return

        if cmd == "BYE":
            self.proto_ver = 1
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.ACK, gtx.Status.OK, self._dev_flags(), req_id, 0, 0, b"", proto_ver=1
                )
            )
            return

        if cmd == "DEL_FINDING":
            if self.proto_ver != 2:
                self._send_error(req_id, gtx.Status.BAD_REQ, "DEL_FINDING requires protocol v2", proto_ver=1)
                return
            if self.capture_active:
                self._send_error(req_id, gtx.Status.BUSY, "capture active")
                return
            if not self.sd_mounted:
                self._send_error(req_id, gtx.Status.NO_SD, "microSD not mounted")
                return
            if len(args) != 3:
                self._send_error(req_id, gtx.Status.BAD_REQ, "DEL_FINDING requires hunt8 elapsed_s log_crc32")
                return
            hunt8, elapsed_s_str, crc_hex = args
            if len(hunt8) != 8 or not hunt8.isdigit() or hunt8 == "00000000":
                self._send_error(req_id, gtx.Status.BAD_REQ, "invalid hunt8")
                return
            if not elapsed_s_str.isdigit() or int(elapsed_s_str) >= gtx.MAX_SESSION_PART_SEC:
                self._send_error(req_id, gtx.Status.BAD_REQ, "invalid elapsed_s")
                return
            if len(crc_hex) != 8 or any(ch not in "0123456789ABCDEF" for ch in crc_hex):
                self._send_error(req_id, gtx.Status.BAD_REQ, "invalid log_crc32")
                return
            if self.del_finding_behavior == "drop":
                return
            if self.del_finding_behavior == "busy":
                self._send_error(req_id, gtx.Status.BUSY, "delete confirmation pending")
                return
            if self.del_finding_behavior == "canceled":
                self._send_error(req_id, gtx.Status.CANCELED, "canceled on device")
                return
            log_fid = f"S/{hunt8}/LOG.CSV"
            if log_fid not in self.files:
                self._send_error(req_id, gtx.Status.NOT_FOUND, "LOG.CSV not found")
                return
            actual_crc = gtx.crc32_ieee(self.files[log_fid]["data"])
            expected_crc = int(crc_hex, 16)
            if self.del_finding_behavior == "stale" or actual_crc != expected_crc:
                self._send_error(
                    req_id, gtx.Status.STALE, "LOG.CSV checksum mismatch", expected_crc, actual_crc
                )
                return
            self.storage_epoch += 1
            ov = self.del_finding_ack_override or {}
            self._enqueue_frame(
                gtx.encode_frame(
                    ov.get("msg_type", gtx.MsgType.ACK),
                    gtx.Status.OK,
                    self._dev_flags(),
                    req_id,
                    ov.get("arg0", 0),
                    ov.get("arg1", 0),
                    ov.get("payload", b""),
                    proto_ver=ov.get("proto_ver", 2),
                )
            )
            return

        # Data commands check capture_active & sd_mounted
        if self.capture_active:
            self._send_error(req_id, gtx.Status.BUSY, "capture active")
            return
        if not self.sd_mounted:
            self._send_error(req_id, gtx.Status.NO_SD, "microSD not mounted")
            return

        if cmd == "LIST":
            cursor = int(args[0]) if args else 0
            sids = sorted(self.sessions.keys(), reverse=True)
            buf = bytearray()
            next_cursor = 0
            extra = 0
            for i in range(cursor, len(sids)):
                s = self.sessions[sids[i]]
                row = (
                    f"{sids[i]}\t{s['log_ver']}\t{s['start']}\t{s['duration_s']}\t"
                    f"{s['findings']}\t{s['starred']}\t{s['status']}\t{int(s['has_bak'])}\t{s['total_bytes']}\n"
                ).encode("ascii")
                if len(buf) + len(row) > self.page_limit and len(buf) > 0:
                    extra |= gtx.FLAG_MORE_CHUNKS
                    next_cursor = i
                    break
                buf.extend(row)
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.LIST, gtx.Status.OK, self._dev_flags(extra), req_id,
                    self.storage_epoch, next_cursor, bytes(buf)
                )
            )
            return

        if cmd == "SESSION":
            sid = args[0]
            if sid not in self.sessions:
                self._send_error(req_id, gtx.Status.NOT_FOUND, "session not found")
                return
            s = self.sessions[sid]
            s_files = [fid for fid in self.files if fid.startswith(f"S/{sid}/")]
            payload = (
                f"id={sid}\nlog_ver={s['log_ver']}\nstart={s['start']}\n"
                f"duration_s={s['duration_s']}\nfindings={s['findings']}\nstarred={s['starred']}\n"
                f"status={s['status']}\nhas_log={int(s.get('has_log', True))}\n"
                f"has_bak={int(s['has_bak'])}\nhas_stars={int(s.get('has_stars', False))}\n"
                f"has_stars_bak={int(s.get('has_stars_bak', False))}\n"
                f"file_count={len(s_files)}\ntotal_bytes={s['total_bytes']}\nepoch={self.storage_epoch}\n"
            ).encode("ascii")
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.SESSION, gtx.Status.OK, self._dev_flags(), req_id,
                    self.storage_epoch, len(s_files), payload
                )
            )
            return

        if cmd == "FILES":
            sid = args[0]
            cursor = int(args[1]) if len(args) > 1 else 0
            if sid not in self.sessions:
                self._send_error(req_id, gtx.Status.NOT_FOUND, "session not found")
                return
            fids = sorted(fid for fid in self.files if fid.startswith(f"S/{sid}/"))
            buf = bytearray()
            next_cursor = 0
            extra = 0
            for i in range(cursor, len(fids)):
                fid = fids[i]
                f = self.files[fid]
                row = f"{fid}\t{f['rel_path']}\t{len(f['data'])}\t{f['mtime']}\t{self._file_etag(fid)}\t{f['kind']}\n".encode("ascii")
                if len(buf) + len(row) > self.page_limit and len(buf) > 0:
                    extra |= gtx.FLAG_MORE_CHUNKS
                    next_cursor = i
                    break
                buf.extend(row)
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.FILES, gtx.Status.OK, self._dev_flags(extra), req_id,
                    self.storage_epoch, next_cursor, bytes(buf)
                )
            )
            return

        if cmd == "ROOT":
            cursor = int(args[0]) if args else 0
            fids = sorted((fid for fid in self.files if fid.startswith("R/")), reverse=True)
            buf = bytearray()
            next_cursor = 0
            extra = 0
            for i in range(cursor, len(fids)):
                fid = fids[i]
                f = self.files[fid]
                row = f"{fid}\t{f['rel_path']}\t{len(f['data'])}\t{f['mtime']}\t{self._file_etag(fid)}\t{f['kind']}\n".encode("ascii")
                if len(buf) + len(row) > self.page_limit and len(buf) > 0:
                    extra |= gtx.FLAG_MORE_CHUNKS
                    next_cursor = i
                    break
                buf.extend(row)
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.ROOT, gtx.Status.OK, self._dev_flags(extra), req_id,
                    self.storage_epoch, next_cursor, bytes(buf)
                )
            )
            return

        if cmd == "READ":
            self._read_cmd_count += 1
            if self.disconnect_on_read_call == self._read_cmd_count:
                self._open = False
                raise gtx.GtxTransportError("simulated USB cable unplug")
            if self.ui_cancel_on_read_call == self._read_cmd_count:
                self._send_error(req_id, gtx.Status.CANCELED, "canceled on device")
                return
            if self.mutate_file_on_read_call is not None:
                trigger, target_fid, new_bytes = self.mutate_file_on_read_call
                if self._read_cmd_count == trigger:
                    self.files[target_fid]["data"] = new_bytes
                    self.storage_epoch += 1

            fid = args[0]
            offset = int(args[1])
            req_len = int(args[2])
            expected_etag = args[3].upper() if len(args) > 3 else None

            if req_len > gtx.MAX_PAYLOAD:
                self._send_error(req_id, gtx.Status.TOO_LARGE, "length exceeds max_chunk=4096", req_len, 4096)
                return
            if fid not in self.files:
                if expected_etag:
                    self._send_error(req_id, gtx.Status.STALE, "file removed", int(expected_etag, 16), 0)
                else:
                    self._send_error(req_id, gtx.Status.NOT_FOUND, "file not found")
                return

            actual_etag = self._file_etag(fid)
            if expected_etag is not None and expected_etag != actual_etag:
                self._send_error(
                    req_id,
                    gtx.Status.STALE,
                    "file modified or remounted",
                    int(expected_etag, 16),
                    int(actual_etag, 16),
                )
                return

            data = self.files[fid]["data"]
            fsize = len(data)
            if offset > fsize:
                self._send_error(req_id, gtx.Status.BAD_RANGE, "offset past EOF", offset, fsize)
                return

            chunk = data[offset : offset + req_len]
            is_eof = (offset + len(chunk) == fsize)
            extra = gtx.FLAG_EOF if is_eof else 0
            self._enqueue_frame(
                gtx.encode_frame(
                    gtx.MsgType.DATA, gtx.Status.OK, self._dev_flags(extra), req_id, offset, fsize, chunk,
                    proto_ver=self.proto_ver,
                )
            )
            return

        self._send_error(req_id, gtx.Status.BAD_REQ, "unknown command")

    def write_all(self, data: bytes, timeout: float = 1.0) -> None:
        if not self._open:
            raise gtx.GtxTransportError("port closed")
        # Simulate byte-by-byte stream ingestion
        for b in data:
            if b in (0x0A, 0x0D):
                if self._tx_line_buf:
                    line = self._tx_line_buf.decode("ascii", errors="replace")
                    self._tx_line_buf.clear()
                    self._handle_command(line)
            else:
                self._tx_line_buf.append(b)

    def read_some(self, max_bytes: int, timeout: float) -> bytes:
        if not self._open:
            raise gtx.GtxTransportError("port disconnected")
        if not self._rx_queue:
            # Tiny sleep so timeout loops finish quickly in tests without burning CPU
            return b""
        limit = max_bytes
        if self.read_fragment_sizes:
            frag = self.read_fragment_sizes[self._frag_idx % len(self.read_fragment_sizes)]
            self._frag_idx += 1
            limit = min(limit, frag)
        if self.disconnect_after_bytes is not None:
            remain_ok = self.disconnect_after_bytes - self._bytes_delivered
            if remain_ok <= 0:
                self._open = False
                raise gtx.GtxTransportError("USB disconnected mid-frame")
            limit = min(limit, remain_ok)

        out = bytes(self._rx_queue[:limit])
        del self._rx_queue[:limit]
        self._bytes_delivered += len(out)
        return out


# ============================================================================
# Helper Fixture Builder
# ============================================================================


def build_populated_mock(**kwargs) -> MockTab5Transport:
    mock = MockTab5Transport(**kwargs)
    log7 = b"GT4,00000007,60,2026-12-12 23:55:00,deadbeef\nEND\n"
    wav7 = bytes((i * 37 + 13) & 0xFF for i in range(10500))  # 3 chunks (4096 + 4096 + 2308)
    bmp7 = b"BM" + bytes((i * 11) & 0xFF for i in range(5000))
    evp1 = b"RIFF" + bytes((i * 7 + 5) & 0xFF for i in range(6000))
    evid1 = b"BM" + bytes((i * 19) & 0xFF for i in range(1200))

    mock.files["S/00000007/LOG.CSV"] = {
        "rel_path": "GT/00000007/LOG.CSV",
        "data": log7,
        "mtime": 1765583700,
        "kind": "log",
    }
    mock.files["S/00000007/M00/00012.WAV"] = {
        "rel_path": "GT/00000007/M00/00012.WAV",
        "data": wav7,
        "mtime": 1765583712,
        "kind": "audio",
    }
    mock.files["S/00000007/M00/00015.BMP"] = {
        "rel_path": "GT/00000007/M00/00015.BMP",
        "data": bmp7,
        "mtime": 1765583715,
        "kind": "photo",
    }
    mock.sessions["00000007"] = {
        "log_ver": "GT4",
        "start": "2026-12-12 23:55:00",
        "duration_s": 60,
        "findings": 2,
        "starred": 1,
        "status": "complete",
        "has_bak": False,
        "total_bytes": len(log7) + len(wav7) + len(bmp7),
    }

    # Add a damaged session (00000006)
    bad_log6 = b"CORRUPT_HEADER\n"
    mock.files["S/00000006/LOG.CSV"] = {
        "rel_path": "GT/00000006/LOG.CSV",
        "data": bad_log6,
        "mtime": 1765580000,
        "kind": "log",
    }
    mock.sessions["00000006"] = {
        "log_ver": "UNKNOWN",
        "start": "-",
        "duration_s": 0,
        "findings": 0,
        "starred": 0,
        "status": "damaged",
        "has_bak": False,
        "total_bytes": len(bad_log6),
    }

    # Root evidence files
    mock.files["R/EVP_20261212_235500.WAV"] = {
        "rel_path": "EVP_20261212_235500.WAV",
        "data": evp1,
        "mtime": 1765583750,
        "kind": "evp_audio",
    }
    mock.files["R/EVID_20261212_235510.BMP"] = {
        "rel_path": "EVID_20261212_235510.BMP",
        "data": evid1,
        "mtime": 1765583760,
        "kind": "evid_photo",
    }
    return mock


# ============================================================================
# 1. Protocol Spec Contract Verification (parses docs/ghosttrap-usb-protocol.md)
# ============================================================================


class TestProtocolDocVectors(unittest.TestCase):
    """Extract and verify EVERY CRC-32, ETag, and wire packet vector in docs/ghosttrap-usb-protocol.md."""

    @staticmethod
    def _parse_vectors() -> List[Dict[str, str]]:
        doc_path = REPO_ROOT / "docs" / "ghosttrap-usb-protocol.md"
        text = doc_path.read_text(encoding="utf-8")
        blocks = re.findall(r"```gtx-vector\n(.*?)```", text, flags=re.DOTALL)
        parsed: List[Dict[str, str]] = []
        for blk in blocks:
            kv: Dict[str, str] = {}
            cur_key: Optional[str] = None
            for raw_line in blk.splitlines():
                line = raw_line.strip()
                if not line:
                    continue
                if "=" in line and not re.fullmatch(r"[0-9A-Fa-f ]+", line):
                    k, v = line.split("=", 1)
                    cur_key = k.strip()
                    kv[cur_key] = v.strip()
                elif cur_key is not None:
                    kv[cur_key] = (kv[cur_key] + " " + line).strip()
            parsed.append(kv)
        return parsed

    def test_all_documented_vectors_verify_programmatically(self) -> None:
        vectors = self._parse_vectors()
        crc_seen = []
        etag_seen = []
        frame_seen = []

        for v in vectors:
            kind = v["kind"]
            name = v["name"]
            if kind == "crc32":
                data = bytes.fromhex(v.get("input_hex", ""))
                expected = int(v["expected_crc32"], 16)
                self.assertEqual(gtx.crc32_ieee(data), expected, f"CRC-32 mismatch for {name}")
                crc_seen.append(name)

            elif kind == "etag":
                epoch = int(v["storage_epoch"])
                fsize = int(v["file_size"])
                mtime = int(v["mtime"])
                file_id = v["file_id"]
                expected_input = bytes.fromhex(v["input_hex"])
                built_input = struct.pack("<IQQ", epoch, fsize, mtime) + file_id.encode("ascii")
                self.assertEqual(built_input, expected_input, f"ETag input bytes mismatch for {name}")
                expected_etag = int(v["expected_etag"], 16)
                self.assertEqual(
                    gtx.compute_etag(epoch, fsize, mtime, file_id),
                    expected_etag,
                    f"ETag CRC mismatch for {name}",
                )
                etag_seen.append(name)

            elif kind == "frame":
                raw = bytes.fromhex(v["frame_hex"])
                frame = gtx.decode_frame(raw)
                expected_proto = int(v.get("proto_ver", str(gtx.PROTO_VER)), 0)
                self.assertEqual(frame.magic, gtx.MAGIC, f"{name} magic")
                self.assertEqual(frame.proto_ver, expected_proto, f"{name} proto_ver")
                self.assertEqual(int(frame.msg_type), int(v["msg_type"], 0), f"{name} msg_type")
                self.assertEqual(int(frame.status), int(v["status"], 0), f"{name} status")
                self.assertEqual(frame.flags, int(v["flags"], 0), f"{name} flags")
                self.assertEqual(frame.req_id, int(v["req_id"], 0), f"{name} req_id")
                self.assertEqual(frame.payload_len, int(v["payload_len"], 0), f"{name} payload_len")
                self.assertEqual(len(frame.payload), frame.payload_len, f"{name} len(payload)")
                self.assertEqual(frame.arg0, int(v["arg0"], 0), f"{name} arg0")
                self.assertEqual(frame.arg1, int(v["arg1"], 0), f"{name} arg1")
                self.assertEqual(frame.crc32, int(v["crc32"], 16), f"{name} crc32")

                # Re-encode and verify byte-for-byte identity
                reencoded = gtx.encode_frame(
                    frame.msg_type,
                    frame.status,
                    frame.flags,
                    frame.req_id,
                    frame.arg0,
                    frame.arg1,
                    frame.payload,
                    proto_ver=frame.proto_ver,
                )
                self.assertEqual(reencoded, raw, f"{name} re-encoded bytes differ")
                frame_seen.append(name)
            else:
                self.fail(f"Unknown gtx-vector kind: {kind}")

        self.assertGreaterEqual(len(crc_seen), 2)
        self.assertIn("empty", crc_seen)
        self.assertIn("123456789", crc_seen)
        self.assertGreaterEqual(len(etag_seen), 1)
        for req_frame in (
            "hello_ok",
            "data_eof",
            "error_busy",
            "ack_bye",
            "error_stale",
            "hello_v2_ok",
            "del_finding_v1_refused",
            "del_finding_v2_ack",
            "del_finding_v2_canceled",
            "del_finding_v2_stale",
        ):
            self.assertIn(req_frame, frame_seen)


# ============================================================================
# 2. Framing, Partial Reads, Noise Resync, CRC & Timeout Retry Tests
# ============================================================================


class TestFramingAndResilience(unittest.TestCase):
    def test_one_byte_fragmented_reads_and_leading_telemetry_resync(self) -> None:
        noise = (
            b"[TAB5-LIVE] up=15s rst=1 scr=6 rot=1(1280x720,AUTO) | FPS=60.0\n"
            b"[TAB5-WIFI] gen=3 mode=passive dur=120ms raw=12\n"
            b"[TAB5-BLE] gen=4 active=2\n"
            b"GTX\x01\x99\xFF\x00\x00false_magic_noise_inside_stream"
        )
        mock = build_populated_mock(read_fragment_sizes=[1], leading_noise=noise)
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)

        hello = client.hello()
        self.assertEqual(hello.device, "GhostTrap-Tab5")
        self.assertEqual(hello.fw, "1.1.0")
        self.assertEqual(hello.max_chunk, 4096)
        self.assertTrue(hello.sd_mounted)
        self.assertFalse(hello.capture_active)

        st = client.status()
        self.assertTrue(st.sd)
        self.assertFalse(st.capture)
        self.assertEqual(st.sessions, 2)
        self.assertEqual(st.epoch, 1)

    def test_odd_fragment_sizes_full_multi_chunk_download(self) -> None:
        mock = build_populated_mock(read_fragment_sizes=[3, 7, 13, 1, 29, 251])
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=2)
        client.hello()

        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "00012.WAV"
            res = client.download_file("S/00000007/M00/00012.WAV", dest)
            self.assertEqual(res.file_size, 10500)
            self.assertEqual(res.bytes_transferred, 10500)
            self.assertEqual(dest.read_bytes(), mock.files["S/00000007/M00/00012.WAV"]["data"])

    def test_crc_mismatch_triggers_retry_and_recovers(self) -> None:
        mock = build_populated_mock()
        mock.open()
        mock.corrupt_next_frames = 2  # Fail twice, succeed on 3rd try
        client = gtx.GtxClient(mock, timeout=1.0, retries=3)

        hello = client.hello()
        self.assertEqual(hello.device, "GhostTrap-Tab5")
        self.assertEqual(len(mock.commands_received), 3)

    def test_crc_mismatch_exhausted_raises_crc_error(self) -> None:
        mock = build_populated_mock()
        mock.open()
        mock.corrupt_next_frames = 5
        client = gtx.GtxClient(mock, timeout=0.5, retries=2)

        with self.assertRaises(gtx.GtxCrcError):
            client.hello()
        self.assertEqual(len(mock.commands_received), 3)

    def test_timeout_triggers_retry_and_recovers(self) -> None:
        mock = build_populated_mock()
        mock.open()
        mock.drop_next_frames = 1  # First HELLO dropped, retry succeeds
        client = gtx.GtxClient(mock, timeout=0.15, retries=2)

        hello = client.hello()
        self.assertEqual(hello.device, "GhostTrap-Tab5")
        self.assertEqual(len(mock.commands_received), 2)

    def test_timeout_exhausted_raises_timeout_error(self) -> None:
        mock = build_populated_mock()
        mock.open()
        mock.drop_next_frames = 5
        client = gtx.GtxClient(mock, timeout=0.12, retries=1)

        with self.assertRaises(gtx.GtxTimeoutError):
            client.hello()


# ============================================================================
# 3. Resume, STALE Handling, Cancel & USB Disconnect Tests
# ============================================================================


class TestResumeStaleCancelDisconnect(unittest.TestCase):
    def test_resume_from_truncated_file_matches_sha256(self) -> None:
        mock = build_populated_mock()
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()

        fid = "S/00000007/M00/00012.WAV"
        full_data = mock.files[fid]["data"]
        etag = mock._file_etag(fid)

        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "clip.wav"
            # Pre-populate first 5000 bytes (mid-file, unaligned to 4096)
            dest.write_bytes(full_data[:5000])

            res = client.download_file(
                fid, dest, expected_size=len(full_data), expected_etag=etag, mtime=1765583712, resume=True
            )
            self.assertFalse(res.skipped)
            self.assertEqual(res.resumed_from, 5000)
            self.assertEqual(res.bytes_transferred, len(full_data) - 5000)
            self.assertEqual(dest.read_bytes(), full_data)
            self.assertEqual(int(dest.stat().st_mtime), 1765583712)

            # Second --resume call should skip cleanly (0 bytes transferred)
            res2 = client.download_file(
                fid, dest, expected_size=len(full_data), expected_etag=etag, mtime=1765583712, resume=True
            )
            self.assertTrue(res2.skipped)
            self.assertEqual(res2.bytes_transferred, 0)

    def test_stale_etag_auto_restarts_from_offset_zero(self) -> None:
        mock = build_populated_mock()
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()

        fid = "S/00000007/M00/00012.WAV"
        old_data = mock.files[fid]["data"]
        old_etag = mock._file_etag(fid)
        new_data = b"NEW_FILE_VERSION_" + bytes((i * 53) & 0xFF for i in range(9000))

        # Mutate the file & bump storage_epoch when READ #1 arrives
        mock.mutate_file_on_read_call = (1, fid, new_data)

        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "clip.wav"
            dest.write_bytes(old_data[:4096])

            res = client.download_file(
                fid,
                dest,
                expected_size=len(old_data),
                expected_etag=old_etag,
                resume=True,
                restart_on_stale=True,
            )
            self.assertTrue(res.restarted_stale)
            self.assertEqual(res.file_size, len(new_data))
            self.assertEqual(dest.read_bytes(), new_data)

    def test_stale_etag_strict_mode_raises(self) -> None:
        mock = build_populated_mock()
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()

        fid = "S/00000007/M00/00012.WAV"
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "clip.wav"
            with self.assertRaises(gtx.GtxProtocolError) as ctx:
                client.download_file(fid, dest, expected_etag="DEADBEEF", restart_on_stale=False)
            self.assertEqual(ctx.exception.status, gtx.Status.STALE)

    def test_on_device_ui_cancel_mid_download(self) -> None:
        mock = build_populated_mock()
        mock.open()
        mock.ui_cancel_on_read_call = 2  # Chunk 1 succeeds, chunk 2 returns CANCELED
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()

        fid = "S/00000007/M00/00012.WAV"
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "clip.wav"
            with self.assertRaises(gtx.GtxCanceledError) as ctx:
                client.download_file(fid, dest)
            self.assertEqual(ctx.exception.status, gtx.Status.CANCELED)
            # Partial first chunk remains safely on disk for later resume
            self.assertEqual(dest.stat().st_size, 4096)

    def test_host_ctrl_c_cancel_sends_cancel_command(self) -> None:
        mock = build_populated_mock()
        mock.open()
        cancel_ev = threading.Event()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1, cancel_event=cancel_ev)
        client.hello()

        def on_progress(done: int, _total: int) -> None:
            if done >= 4096:
                cancel_ev.set()

        fid = "S/00000007/M00/00012.WAV"
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "clip.wav"
            with self.assertRaises(gtx.GtxCanceledError):
                client.download_file(fid, dest, progress_cb=on_progress)
            self.assertTrue(any(cmd.endswith(" CANCEL") for cmd in mock.commands_received))
            self.assertEqual(dest.stat().st_size, 4096)

    def test_usb_disconnect_mid_transfer_raises_transport_error_and_allows_resume(self) -> None:
        mock = build_populated_mock()
        mock.open()
        mock.disconnect_on_read_call = 2  # Disconnect on 2nd READ chunk
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()

        fid = "S/00000007/M00/00012.WAV"
        full_data = mock.files[fid]["data"]

        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "clip.wav"
            with self.assertRaises(gtx.GtxTransportError):
                client.download_file(fid, dest, expected_etag=mock._file_etag(fid))
            self.assertEqual(dest.stat().st_size, 4096)

            # Reconnect and resume cleanly
            mock.disconnect_on_read_call = None
            mock.open()
            client2 = gtx.GtxClient(mock, timeout=2.0, retries=1)
            client2.hello()
            res = client2.download_file(fid, dest, resume=True)
            self.assertEqual(res.resumed_from, 4096)
            self.assertEqual(dest.read_bytes(), full_data)


# ============================================================================
# 4. Device States, Pagination, Full Archive Downloads & Safe Discovery
# ============================================================================


class TestDeviceStatesPaginationAndDiscovery(unittest.TestCase):
    def test_busy_during_active_capture(self) -> None:
        mock = build_populated_mock(capture_active=True)
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)

        hello = client.hello()
        self.assertTrue(hello.capture_active)
        st = client.status()
        self.assertTrue(st.capture)

        with self.assertRaises(gtx.GtxProtocolError) as ctx:
            client.list_sessions()
        self.assertEqual(ctx.exception.status, gtx.Status.BUSY)

        client.cancel()
        client.bye()

    def test_no_sd_card(self) -> None:
        mock = build_populated_mock(sd_mounted=False)
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)

        hello = client.hello()
        self.assertFalse(hello.sd_mounted)
        with self.assertRaises(gtx.GtxProtocolError) as ctx:
            client.root()
        self.assertEqual(ctx.exception.status, gtx.Status.NO_SD)

    def test_empty_sd_card(self) -> None:
        mock = MockTab5Transport(sd_mounted=True)
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()
        self.assertEqual(client.list_sessions(), [])
        self.assertEqual(client.root(), [])

    def test_damaged_session_metadata(self) -> None:
        mock = build_populated_mock()
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()
        sessions = client.list_sessions()
        by_id = {s.session_id: s for s in sessions}
        self.assertEqual(by_id["00000006"].status, "damaged")
        self.assertEqual(by_id["00000006"].log_ver, "UNKNOWN")
        detail = client.session(6)
        self.assertEqual(detail.session_id, "00000006")
        self.assertEqual(detail.status, "damaged")

    def test_paginated_list_files_root_and_full_download(self) -> None:
        # Force tiny page_limit (110 bytes) so LIST, FILES, and ROOT each span multiple pages!
        mock = MockTab5Transport(page_limit=110)
        for sid_num in range(1, 7):
            sid = f"{sid_num:08d}"
            total = 0
            for idx in range(4):
                fid = f"S/{sid}/M00/{idx:05d}.WAV"
                rel = f"GT/{sid}/M00/{idx:05d}.WAV"
                data = f"sess{sid_num}-clip{idx}-".encode("ascii") * 40
                mock.files[fid] = {"rel_path": rel, "data": data, "mtime": 1765580000 + sid_num * 10 + idx, "kind": "audio"}
                total += len(data)
            mock.sessions[sid] = {
                "log_ver": "GT4",
                "start": f"2026-12-12 20:0{sid_num}:00",
                "duration_s": 30,
                "findings": 4,
                "starred": 0,
                "status": "complete",
                "has_bak": False,
                "total_bytes": total,
            }
        for r_idx in range(5):
            fid = f"R/EVP_20261212_23000{r_idx}.WAV"
            mock.files[fid] = {
                "rel_path": f"EVP_20261212_23000{r_idx}.WAV",
                "data": f"root-evp-{r_idx}".encode("ascii") * 30,
                "mtime": 1765590000 + r_idx,
                "kind": "evp_audio",
            }

        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()

        # Verify multi-page LIST
        sessions = client.list_sessions()
        self.assertEqual([s.session_id for s in sessions], [f"{n:08d}" for n in range(6, 0, -1)])
        list_cmds = [c for c in mock.commands_received if " LIST" in c]
        self.assertGreaterEqual(len(list_cmds), 3)

        # Verify multi-page FILES
        files = client.files(6)
        self.assertEqual(len(files), 4)
        files_cmds = [c for c in mock.commands_received if " FILES " in c]
        self.assertGreaterEqual(len(files_cmds), 2)

        # Verify multi-page ROOT
        roots = client.root()
        self.assertEqual(len(roots), 5)
        root_cmds = [c for c in mock.commands_received if " ROOT" in c]
        self.assertGreaterEqual(len(root_cmds), 2)

        # Full archive download (all sessions + root) preserving structure & mtimes
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "archive"
            results = client.download_all(out_dir, include_root=True)
            self.assertEqual(len(results), 6 * 4 + 5)
            for fid, meta in mock.files.items():
                saved = out_dir / meta["rel_path"]
                self.assertTrue(saved.is_file(), f"missing downloaded file {saved}")
                self.assertEqual(saved.read_bytes(), meta["data"])
                self.assertEqual(int(saved.stat().st_mtime), meta["mtime"])

            # Re-run with --resume: every file skipped (0 bytes transferred)
            results2 = client.download_all(out_dir, resume=True, include_root=True)
            self.assertTrue(all(r.skipped for r in results2))
            self.assertEqual(sum(r.bytes_transferred for r in results2), 0)

    def test_discovery_filters_vid_pid_and_ignores_non_ghosttrap(self) -> None:
        # 1. Verify sysfs VID:PID filtering skips non-303a:1001 ttyACM0 completely
        with tempfile.TemporaryDirectory() as tmp:
            sys_tty = Path(tmp) / "sys_tty"
            # ttyACM0 = unrelated USB headset / modem (VID 1234 / PID 5678)
            usb0 = Path(tmp) / "usb0"
            (usb0 / "1-1:1.0").mkdir(parents=True)
            (usb0 / "idVendor").write_text("1234\n")
            (usb0 / "idProduct").write_text("5678\n")
            (sys_tty / "ttyACM0").mkdir(parents=True)
            os.symlink(usb0 / "1-1:1.0", sys_tty / "ttyACM0" / "device")

            # ttyACM1 = Espressif USB-Serial-JTAG (303a:1001)
            usb1 = Path(tmp) / "usb1"
            (usb1 / "1-2:1.0").mkdir(parents=True)
            (usb1 / "idVendor").write_text("303a\n")
            (usb1 / "idProduct").write_text("1001\n")
            (sys_tty / "ttyACM1").mkdir(parents=True)
            os.symlink(usb1 / "1-2:1.0", sys_tty / "ttyACM1" / "device")

            cands = gtx.enumerate_candidate_ports(sys_class_tty=sys_tty)
            self.assertEqual(cands, ["/dev/ttyACM1"])

        # 2. Verify HELLO verification ignores a non-GhostTrap 303a:1001 board cleanly
        non_gt = MockTab5Transport(device_name="OtherESP32Project")
        silent = MockTab5Transport()
        silent.drop_next_frames = 10
        real_gt = build_populated_mock()
        ports_map = {
            "/dev/fake_silent": silent,
            "/dev/fake_other": non_gt,
            "/dev/fake_tab5": real_gt,
        }
        found = gtx.discover_devices(
            ports=list(ports_map.keys()),
            timeout=0.12,
            transport_factory=lambda p: ports_map[p],
        )
        self.assertEqual(len(found), 1)
        self.assertEqual(found[0].port, "/dev/fake_tab5")
        self.assertEqual(found[0].hello.device, "GhostTrap-Tab5")
        # Probe should have sent BYE cleanly and closed the port
        self.assertTrue(any(cmd.endswith(" BYE") for cmd in real_gt.commands_received))
        self.assertFalse(real_gt.is_open)

    def test_benchmark_helper(self) -> None:
        mock = build_populated_mock()
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=1)
        client.hello()
        stats = gtx._run_benchmark(client, None, 20000)
        self.assertEqual(stats["file_id"], "S/00000007/M00/00012.WAV")
        self.assertGreaterEqual(stats["bytes_transferred"], 20000)
        self.assertGreater(stats["chunks"], 0)
        self.assertGreater(stats["throughput_kbps"], 0.0)


# ============================================================================
# 5. Protocol v2 Negotiation & Confirmed DEL_FINDING Tests
# ============================================================================


class TestProtocolV2DelFinding(unittest.TestCase):
    def test_v1_advertises_delete_v2_and_refuses_del_finding(self) -> None:
        mock = build_populated_mock()
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=2)

        h1 = client.hello(1)
        self.assertEqual(h1.proto, 1)
        self.assertIn("READONLY", h1.caps)
        self.assertIn("DELETE_V2", h1.caps)
        self.assertTrue(h1.supports_delete_v2)

        log_crc = f"{gtx.crc32_ieee(mock.files['S/00000007/LOG.CSV']['data']):08X}"
        with self.assertRaises(gtx.GtxProtocolError) as ctx:
            client.del_finding("00000007", 12, log_crc, timeout=2.0)
        self.assertEqual(ctx.exception.status, gtx.Status.BAD_REQ)
        self.assertIsNotNone(ctx.exception.frame)
        self.assertEqual(ctx.exception.frame.proto_ver, 1)
        self.assertIn("requires protocol v2", ctx.exception.reason)

    def test_v2_negotiation_and_del_finding_auto_crc_ack(self) -> None:
        mock = build_populated_mock()
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=3)

        h2 = client.hello(2)
        self.assertEqual(h2.proto, 2)
        self.assertEqual(client.proto_ver, 2)
        self.assertIn("DELETE_V2", h2.caps)
        self.assertNotIn("READONLY", h2.caps)

        # Omit CRC -> client downloads S/00000007/LOG.CSV and computes exact CRC-32
        ack = client.del_finding(7, 12)
        self.assertEqual(ack.proto_ver, 2)
        self.assertEqual(ack.msg_type, gtx.MsgType.ACK)
        self.assertEqual(ack.status, gtx.Status.OK)
        self.assertEqual(ack.payload_len, 0)

        expected_crc = f"{gtx.crc32_ieee(mock.files['S/00000007/LOG.CSV']['data']):08X}"
        del_cmds = [c for c in mock.commands_received if " DEL_FINDING " in c]
        self.assertEqual(len(del_cmds), 1)
        self.assertTrue(del_cmds[0].endswith(f" DEL_FINDING 00000007 12 {expected_crc}"))

        # BYE resets negotiated version back to 1
        bye_ack = client.bye()
        self.assertEqual(bye_ack.proto_ver, 1)
        self.assertEqual(client.proto_ver, 1)
        self.assertEqual(mock.proto_ver, 1)

    def test_del_finding_zero_auto_retry_on_timeout_and_crc_error(self) -> None:
        # 1. Timeout must NOT auto-retry even when client.retries == 3
        mock = build_populated_mock()
        mock.open()
        mock.del_finding_behavior = "drop"
        client = gtx.GtxClient(mock, timeout=2.0, retries=3)
        client.hello(2)

        log_crc = f"{gtx.crc32_ieee(mock.files['S/00000007/LOG.CSV']['data']):08X}"
        with self.assertRaises(gtx.GtxTimeoutError):
            client.del_finding("00000007", 12, log_crc, timeout=0.15)
        del_cmds = [c for c in mock.commands_received if " DEL_FINDING " in c]
        self.assertEqual(len(del_cmds), 1, "DEL_FINDING must NEVER auto-retry on timeout!")

        # 2. CRC error on reply must NOT auto-retry either
        mock2 = build_populated_mock()
        mock2.open()
        client2 = gtx.GtxClient(mock2, timeout=2.0, retries=3)
        client2.hello(2)
        mock2.corrupt_next_frames = 1
        with self.assertRaises(gtx.GtxCrcError):
            client2.del_finding("00000007", 12, log_crc, timeout=1.0)
        del_cmds2 = [c for c in mock2.commands_received if " DEL_FINDING " in c]
        self.assertEqual(len(del_cmds2), 1, "DEL_FINDING must NEVER auto-retry on CRC error!")

    def test_del_finding_error_statuses_and_default_45s_timeout(self) -> None:
        self.assertEqual(gtx.DELETE_TIMEOUT_S, 45.0)
        log_crc = f"{gtx.crc32_ieee(build_populated_mock().files['S/00000007/LOG.CSV']['data']):08X}"

        # CANCELED
        mock = build_populated_mock()
        mock.open()
        mock.del_finding_behavior = "canceled"
        client = gtx.GtxClient(mock, timeout=2.0, retries=3)
        client.hello(2)
        with self.assertRaises(gtx.GtxCanceledError) as ctx:
            client.del_finding("00000007", 12, log_crc)
        self.assertEqual(ctx.exception.status, gtx.Status.CANCELED)
        self.assertEqual(ctx.exception.frame.proto_ver, 2)

        # STALE
        mock.del_finding_behavior = "stale"
        with self.assertRaises(gtx.GtxProtocolError) as ctx2:
            client.del_finding("00000007", 12, log_crc)
        self.assertEqual(ctx2.exception.status, gtx.Status.STALE)
        self.assertEqual(ctx2.exception.frame.proto_ver, 2)

        # BUSY
        mock.del_finding_behavior = "busy"
        with self.assertRaises(gtx.GtxProtocolError) as ctx3:
            client.del_finding("00000007", 12, log_crc)
        self.assertEqual(ctx3.exception.status, gtx.Status.BUSY)
        self.assertEqual(ctx3.exception.frame.proto_ver, 2)

        # Client-side validation rejects WholeSession, out-of-range elapsed_s, and lowercase CRC
        with self.assertRaises(ValueError):
            client.del_finding("00000007", 4294967295, log_crc)
        with self.assertRaises(ValueError):
            client.del_finding("00000007", 28800, log_crc)
        with self.assertRaises(ValueError):
            client.del_finding("00000007", 12, "aabbccdd")

    # -- Strict DEL_FINDING ACK validation ----------------------------------

    @staticmethod
    def _v2_client(**mock_kwargs) -> Tuple[MockTab5Transport, gtx.GtxClient, str]:
        mock = build_populated_mock(**mock_kwargs)
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=3)
        client.hello(2)
        log_crc = f"{gtx.crc32_ieee(mock.files['S/00000007/LOG.CSV']['data']):08X}"
        return mock, client, log_crc

    @staticmethod
    def _del_cmds(mock: MockTab5Transport) -> List[str]:
        return [c for c in mock.commands_received if " DEL_FINDING " in c]

    def _assert_spoofed_ack_rejected(self, override: dict, needle: str) -> None:
        mock, client, log_crc = self._v2_client()
        mock.del_finding_ack_override = override
        with self.assertRaises(gtx.GtxError) as ctx:
            client.del_finding("00000007", 12, log_crc, timeout=1.0)
        self.assertNotIsInstance(ctx.exception, gtx.GtxTimeoutError)
        self.assertIn(needle, str(ctx.exception))
        self.assertEqual(len(self._del_cmds(mock)), 1, "DEL_FINDING must never auto-retry")

    def test_spoofed_v1_ack_to_del_finding_rejected(self) -> None:
        self._assert_spoofed_ack_rejected({"proto_ver": 1}, "proto v2")

    def test_v2_ack_with_nonzero_args_rejected(self) -> None:
        self._assert_spoofed_ack_rejected({"arg0": 12, "arg1": 31}, "arg0=12 arg1=31")
        self._assert_spoofed_ack_rejected({"arg0": 0, "arg1": 1}, "arg1=1")

    def test_ack_with_nonempty_payload_rejected(self) -> None:
        self._assert_spoofed_ack_rejected({"payload": b"ok"}, "empty payload")

    def test_del_finding_exactly_one_request_on_success(self) -> None:
        mock, client, log_crc = self._v2_client()
        ack = client.del_finding("00000007", 12, log_crc, timeout=1.0)
        self.assertEqual((ack.proto_ver, ack.arg0, ack.arg1, ack.payload), (2, 0, 0, b""))
        self.assertEqual(len(self._del_cmds(mock)), 1)

    def test_bye_still_accepts_v1_ack_after_v2_session(self) -> None:
        mock, client, log_crc = self._v2_client()
        client.del_finding("00000007", 12, log_crc, timeout=1.0)
        bye = client.bye()
        self.assertEqual(bye.proto_ver, 1)
        self.assertEqual(bye.msg_type, gtx.MsgType.ACK)
        self.assertEqual(client.proto_ver, 1)

    # -- require_delete_v2 capability gate -----------------------------------

    def _gate(self, **knobs) -> Tuple[MockTab5Transport, gtx.GtxClient, gtx.HelloInfo]:
        ctor = {k: knobs.pop(k) for k in ("device_name", "device_id") if k in knobs}
        mock = build_populated_mock(**ctor)
        for k, v in knobs.items():
            setattr(mock, k, v)
        mock.open()
        client = gtx.GtxClient(mock, timeout=2.0, retries=0)
        hello = client.hello(2)
        return mock, client, hello

    def test_require_delete_v2_accepts_honest_v2_device(self) -> None:
        _mock, client, hello = self._gate()
        client.require_delete_v2(hello)  # must not raise

    def test_require_delete_v2_rejects_missing_cap(self) -> None:
        _mock, client, hello = self._gate(hello_caps_override="RESUME,PAGINATE,CRC32")
        with self.assertRaisesRegex(gtx.GtxError, "DELETE_V2"):
            client.require_delete_v2(hello)

    def test_require_delete_v2_is_exact_token_not_substring(self) -> None:
        for caps in ("RESUME,DELETE_V2X", "NODELETE_V2,CRC32", "DELETE_V20", "delete_v2"):
            _mock, client, hello = self._gate(hello_caps_override=caps)
            self.assertFalse(hello.supports_delete_v2, caps)
            with self.assertRaises(gtx.GtxError, msg=caps):
                client.require_delete_v2(hello)

    def test_require_delete_v2_rejects_wrong_device(self) -> None:
        _mock, client, hello = self._gate(device_name="GhostTrap-Tab4")
        with self.assertRaisesRegex(gtx.GtxError, "unexpected device"):
            client.require_delete_v2(hello)

    def test_require_delete_v2_rejects_empty_device_id(self) -> None:
        _mock, client, hello = self._gate(device_id="")
        with self.assertRaisesRegex(gtx.GtxError, "device id"):
            client.require_delete_v2(hello)

    def test_require_delete_v2_rejects_proto_mismatch(self) -> None:
        # HELLO frame header says v1 while payload claims proto=2
        _m1, c1, h1 = self._gate(hello_frame_proto_override=1)
        self.assertEqual(c1.proto_ver, 1)
        with self.assertRaisesRegex(gtx.GtxError, "negotiated protocol v2"):
            c1.require_delete_v2(h1)
        # HELLO frame header says v2 while payload claims proto=1
        _m2, c2, h2 = self._gate(hello_payload_proto_override=1)
        self.assertEqual(c2.proto_ver, 2)
        with self.assertRaisesRegex(gtx.GtxError, "proto=1"):
            c2.require_delete_v2(h2)
        # v1-negotiated session (honest device) is also refused by the gate
        mock = build_populated_mock()
        mock.open()
        c3 = gtx.GtxClient(mock, timeout=2.0, retries=0)
        h3 = c3.hello(1)
        self.assertTrue(h3.supports_delete_v2)
        with self.assertRaises(gtx.GtxError):
            c3.require_delete_v2(h3)

    # -- CLI: gate runs before LOG.CSV read and DEL_FINDING ------------------

    def _run_cli(self, mock: MockTab5Transport, argv: List[str]) -> Tuple[int, str, str]:
        import contextlib
        import io
        from unittest import mock as umock

        out, err = io.StringIO(), io.StringIO()
        with umock.patch.object(gtx, "open_default_transport", return_value=mock), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = gtx.main(["--port", "/dev/null-mock"] + argv)
        return rc, out.getvalue(), err.getvalue()

    def _assert_cli_refuses(self, mock: MockTab5Transport, needle: str) -> None:
        rc, _out, err = self._run_cli(mock, ["del-finding", "00000007", "12"])
        self.assertEqual(rc, 2, err)
        self.assertIn(needle, err)
        self.assertEqual(self._del_cmds(mock), [], "CLI must never send DEL_FINDING")
        self.assertFalse(any(" READ " in c for c in mock.commands_received), "CLI must not read LOG.CSV")

    def test_cli_del_finding_refuses_without_delete_v2_cap(self) -> None:
        mock = build_populated_mock()
        mock.hello_caps_override = "RESUME,PAGINATE,CRC32"
        self._assert_cli_refuses(mock, "DELETE_V2")

    def test_cli_del_finding_refuses_empty_device_id(self) -> None:
        self._assert_cli_refuses(build_populated_mock(device_id=""), "device id")

    def test_cli_del_finding_refuses_hello_proto_mismatch(self) -> None:
        mock = build_populated_mock()
        mock.hello_frame_proto_override = 1
        self._assert_cli_refuses(mock, "negotiated protocol v2")

    def test_cli_del_finding_rejects_spoofed_ack_after_one_request(self) -> None:
        mock = build_populated_mock()
        mock.del_finding_ack_override = {"arg0": 12, "arg1": 31}
        rc, _out, err = self._run_cli(mock, ["del-finding", "00000007", "12", "--json"])
        self.assertEqual(rc, 2, err)
        self.assertIn("arg0=12 arg1=31", err)
        self.assertEqual(len(self._del_cmds(mock)), 1)

    def test_cli_del_finding_success_path(self) -> None:
        mock = build_populated_mock()
        rc, out, err = self._run_cli(mock, ["del-finding", "00000007", "12", "--json"])
        self.assertEqual(rc, 0, err)
        self.assertIn('"proto_ver": 2', out)
        self.assertEqual(len(self._del_cmds(mock)), 1)
        self.assertTrue(mock.commands_received[-1].endswith(" BYE"))

    def test_cli_parsers_for_hello_proto2_and_del_finding(self) -> None:
        parser = gtx.build_arg_parser()
        a1 = parser.parse_args(["hello", "--proto", "2"])
        self.assertEqual(a1.command, "hello")
        self.assertEqual(a1.proto, 2)

        a2 = parser.parse_args(["del-finding", "00000007", "12", "--crc", "AABBCCDD"])
        self.assertEqual(a2.command, "del-finding")
        self.assertEqual(a2.hunt, "00000007")
        self.assertEqual(a2.elapsed_s, 12)
        self.assertEqual(a2.crc, "AABBCCDD")
        self.assertIsNone(a2.timeout)


if __name__ == "__main__":
    unittest.main()
