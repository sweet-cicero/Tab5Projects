# Ghost Trap Tab5 — USB File Transfer & Single-Finding Delete Protocol (`!GTX` v1/v2)

**Status:** Normative companion specification (Firmware `1.1.0`, Protocol `v1` read-only & `v2` single-finding delete)  
**Target Audience:** Windows 10 x64 MASM companion developers, Python/C/C++/Rust tool authors, and QA engineers  
**Hardware:** M5Stack Tab5 (ESP32-P4 native USB-Serial-JTAG / `HWCDC`, VID `0x303A`, PID `0x1001`)

This document is completely self-contained. A Windows 10 x64 MASM developer can implement a full, conformant Ghost Trap USB companion client (v1 read-only browsing/download and optional v2 confirmed single-finding delete) solely from this specification without reading the Tab5 firmware source code.

---

## Table of Contents

1. [Overview & Design Guarantees](#1-overview--design-guarantees)
2. [Device Discovery Procedure](#2-device-discovery-procedure)
3. [USB Connection Settings (Windows 10 x64 MASM & POSIX)](#3-usb-connection-settings-windows-10-x64-masm--posix)
4. [Command Syntax & Complete Command Reference](#4-command-syntax--complete-command-reference)
5. [Binary Response Frame & Payload Schemas](#5-binary-response-frame--payload-schemas)
6. [IEEE 802.3 CRC-32, ETag Specification & Verified Test Vectors](#6-ieee-8023-crc-32-etag-specification--verified-test-vectors)
7. [Timeouts, Retries, Quiet Mode & State Diagram](#7-timeouts-retries-quiet-mode--state-diagram)
8. [Complete Worked Examples](#8-complete-worked-examples)
9. [Firmware & Protocol Compatibility Rules](#9-firmware--protocol-compatibility-rules)

---

## 1. Overview & Design Guarantees

`!GTX` is a half-duplex request–response USB serial protocol built directly into the M5Stack Tab5 Ghost Trap firmware over the ESP32-P4's built-in USB-Serial-JTAG (`HWCDC`) COM port:

- **Protocol v1 (`HELLO` / `HELLO 1`) — strictly read-only:** Every v1 session is strictly read-only. Calling `DEL_FINDING` in v1 is immediately refused with `BAD_REQ (0x04)` (`"BAD_REQ: DEL_FINDING requires protocol v2"`) using version byte `1`. A v1 `HELLO` advertises capability token `DELETE_V2` (`caps=READONLY,RESUME,PAGINATE,CRC32,DELETE_V2`) so clients can detect that the Tab5 supports explicit v2 negotiation.
- **Protocol v2 (`HELLO 2`) — explicit single-finding delete with mandatory on-device confirmation:** Switching explicitly to v2 (`!GTX <id> HELLO 2\n`) sets the binary header `proto_ver` byte at offset `4` to `2` for the `HELLO 2` reply and all subsequent v2 replies, omits `READONLY` from `caps` (`caps=RESUME,PAGINATE,CRC32,DELETE_V2`), and unlocks exactly ONE mutating command: `DEL_FINDING <hunt8> <elapsed_s> <log_crc32>`. Every `DEL_FINDING` requires a deliberate local tap on **`Delete finding`** on the Tab5 touchscreen within `30` seconds; there is no whole-hunt delete, file write, rename, or format command.
- **Automatic downgrade/reset to v1:** Negotiated protocol version resets to `1` on `BYE`, USB disconnect, 15-second idle timeout, or a new v1 `HELLO` (`HELLO` or `HELLO 1`).
- **Half-duplex ASCII commands → Binary CRC-protected frames:**
  - Host → Tab5: Short UTF-8/ASCII command lines (`!GTX ...`, max `160` bytes excluding CR/LF).
  - Tab5 → Host: Uniform little-endian binary frames: `24`-byte header + `0..4096` bytes payload + `4`-byte IEEE 802.3 CRC-32 (`28..4124` bytes total).
- **Little-endian native alignment:** Every multi-byte integer field (`magic`, `req_id`, `payload_len`, `arg0`, `arg1`, `frame_crc32`, and ETag inputs) is little-endian and naturally aligned on 4-byte boundaries for direct x86-64 register loads (`mov eax, dword ptr [rsi+...]`).
- **Hunt-safe & non-blocking:** The Tab5 keeps its 60 FPS UI responsive during transfers and local delete confirmation modals, and never interrupts an active capture hunt. If a hunt is running, `HELLO`, `STATUS`, `CANCEL`, and `BYE` continue to work while SD commands (`LIST`, `SESSION`, `FILES`, `ROOT`, `READ`, `DEL_FINDING`) return `BUSY (0x01)`.
- **Quiet-mode telemetry muting:** While an active `!GTX` session is open, the Tab5 suppresses periodic ASCII telemetry (`[TAB5-LIVE]`, `[TAB5-WIFI]`, `[TAB5-BLE]`, `[TRACE]`, `[TAB5-DIAG]`) and serializes USB TX so ASCII logs never interleave inside binary frames.

---

## 2. Device Discovery Procedure

### 2.1 Candidate USB Hardware Identifiers

The M5Stack Tab5 exposes the ESP32-P4 built-in USB-Serial-JTAG controller as a standard USB CDC-ACM virtual serial port:

| Property | Value |
| --- | --- |
| USB Vendor ID (VID) | `0x303A` (Espressif Systems) |
| USB Product ID (PID) | `0x1001` (USB JTAG/serial debug unit) |
| Windows Hardware ID pattern | `USB\VID_303A&PID_1001` (or `USB\VID_303A&PID_1001&MI_00`) |
| Windows Driver | Built-in `usbser.sys` (inbox on Windows 10/11; no driver install required) |
| Linux `sysfs` identifiers | `idVendor = 303a`, `idProduct = 1001` (`/dev/serial/by-id/*Espressif_USB_JTAG*`) |

### 2.2 Why VID/PID Filtering Alone Is Insufficient (and Necessary)

1. **Why you MUST filter by VID/PID first:** Never blindly probe arbitrary serial ports (`COM1`, Bluetooth SPP ports, modems, headsets, GPS receivers, or unrelated `/dev/ttyACM0` devices). Opening and writing bytes to unrelated serial peripherals can disrupt audio/HID devices or hang virtual COM drivers.
2. **Why VID/PID alone is NOT sufficient:** `0x303A:0x1001` is Espressif's generic USB-Serial-JTAG ID shared across ESP32-C3, ESP32-C6, ESP32-S3, ESP32-H2, and ESP32-P4 development boards running arbitrary firmware. You **must** confirm the device speaks `!GTX` v1 and identifies itself as `device=GhostTrap-Tab5`.

### 2.3 Safe Enumeration & Verification Algorithm

1. **Enumerate candidate ports:**
   - **Windows 10 x64 (SetupAPI):** Call `SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, NULL, NULL, DIGCF_PRESENT)`, iterate with `SetupDiEnumDeviceInfo`, inspect `SPDRP_HARDWAREID` (case-insensitive match for `VID_303A&PID_1001`), and read the `"PortName"` string value (e.g., `"COM7"`) from the device's registry key opened with `SetupDiOpenDevRegKey(..., DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ)`.
   - **Linux:** Inspect `/sys/class/tty/ttyACM*` (and `/sys/class/tty/ttyUSB*`), walk up `device/..` to read `idVendor` and `idProduct`, and keep only `303a:1001`.
2. **Open without resetting:** Open each candidate port (`\\.\COM7` on Windows) with DTR and RTS **disabled** (see Section 3). If the port is already open by another application (`ERROR_ACCESS_DENIED`), skip it cleanly.
3. **Drain stale RX noise:** Flush the OS RX queue (`PurgeComm(hCom, PURGE_RXCLEAR | PURGE_TXCLEAR)`).
4. **Send safe `HELLO` probe:** Transmit:
   ```text
   !GTX 1 HELLO 1\n
   ```
   `HELLO` is completely non-destructive: it does not read or modify the microSD card, does not alter active capture state, and does not navigate away from the user's current screen.
5. **Resync on frame magic & validate:** Read incoming bytes for up to `1500 ms`, scanning for the 4-byte sync sequence `47 54 58 01` (`'G'`, `'T'`, `'X'`, `0x01`), discarding any preceding ASCII telemetry lines (`[TAB5-LIVE]...`, `[TAB5-WIFI]...`, etc.). Once found, read the remaining 20 header bytes, `payload_len` payload bytes, and 4 CRC-32 bytes, then verify:
   - `proto_ver == 1`
   - `msg_type == 0x01` (`HELLO`)
   - `status == 0x00` (`OK`)
   - `req_id == 1`
   - `payload_len <= 4096`
   - Computed IEEE 802.3 CRC-32 over header + payload equals the trailing 4-byte `frame_crc32`
   - Key/value payload contains `device=GhostTrap-Tab5`
6. **Handle non-GhostTrap responses cleanly:** If no valid `HELLO` frame arrives before the timeout, or if CRC/magic/device verification fails, close the handle immediately without error and continue checking the next candidate port.
7. **Close probe-only sessions cleanly:** If you are only discovering devices (and not immediately continuing into a session), send:
   ```text
   !GTX 2 BYE\n
   ```
   and wait briefly (~300 ms) for the `ACK` before closing the port. This immediately clears the Tab5's `"Computer connected"` banner (transitioning to the 3-second `"Computer disconnected"` toast) and resumes normal serial telemetry instead of waiting 15 seconds for the firmware idle timeout.

---

## 3. USB Connection Settings (Windows 10 x64 MASM & POSIX)

> **CRITICAL ESP32-P4 HARDWARE WARNING — DO NOT TOGGLE DTR OR RTS!**  
> The ESP32-P4 USB-Serial-JTAG peripheral interprets DTR/RTS modem control line transitions as hardware reset / ROM bootloader strapping commands (`EN` and `GPIO` boot strap). Setting `DTR_CONTROL_ENABLE`, `RTS_CONTROL_ENABLE`, or calling `EscapeCommFunction(hCom, SETDTR / CLRDTR / SETRTS / CLRRTS)` can **immediately hard-reset the Tab5**, aborting any active hunt and dropping the USB connection.  
> Always keep `fDtrControl = DTR_CONTROL_DISABLE (0)` and `fRtsControl = RTS_CONTROL_DISABLE (0)` on Windows, and `~HUPCL` without `TIOCMSET` toggles on Linux.

### 3.1 Opening the Port (`CreateFileA` / `CreateFileW`)

Always prefix the COM port name with `\\.\` (e.g., `\\.\COM3`, `\\.\COM12`) — Windows requires the device namespace prefix for `COM10` and above, and it works uniformly for `COM1` through `COM256`.

| Parameter | Value | Hex / Constant |
| --- | --- | --- |
| `lpFileName` | `"\\\\.\\COMx"` / `L"\\\\.\\COMx"` | NUL-terminated string |
| `dwDesiredAccess` | `GENERIC_READ \| GENERIC_WRITE` | `0xC0000000` |
| `dwShareMode` | `0` (exclusive) | `0x00000000` |
| `lpSecurityAttributes` | `NULL` | `0` |
| `dwCreationDisposition` | `OPEN_EXISTING` | `3` |
| `dwFlagsAndAttributes` | `FILE_ATTRIBUTE_NORMAL` (sync) or `FILE_FLAG_OVERLAPPED` (async) | `0x00000080` / `0x40000000` |
| `hTemplateFile` | `NULL` | `0` |

After opening, request generous kernel RX/TX queues so multiple 4124-byte frames buffer cleanly without USB bulk stalls:
- `SetupComm(hCom, 16384, 4096)` (16 KiB RX, 4 KiB TX).

### 3.2 `DCB` Structure (Exact Win32/x64 Byte Offsets & Flags)

Call `GetCommState(hCom, &dcb)`, set the required fields below, and apply with `SetCommState(hCom, &dcb)`.

| Offset | Size | Field | Required Value | Notes |
| --- | --- | --- | --- | --- |
| `0x00` | 4 | `DCBlength` | `28` (`0x1C`) | Must be set before `GetCommState` |
| `0x04` | 4 | `BaudRate` | `115200` (`0x0001C200`) | Placeholder — ESP32-P4 `HWCDC` transfers at native USB Full-Speed (12 Mbps) regardless of nominal baud rate |
| `0x08` | 4 | `fFlags` | `0x00000001` | See exact bitfield layout below |
| `0x0C` | 2 | `wReserved` | `0` | Must be zero |
| `0x0E` | 2 | `XonLim` | unchanged / `2048` | Unused (XON/XOFF disabled) |
| `0x10` | 2 | `XoffLim` | unchanged / `512` | Unused (XON/XOFF disabled) |
| `0x12` | 1 | `ByteSize` | `8` | 8 data bits |
| `0x13` | 1 | `Parity` | `0` (`NOPARITY`) | No parity |
| `0x14` | 1 | `StopBits` | `0` (`ONESTOPBIT`) | 1 stop bit (8N1) |
| `0x15` | 1 | `XonChar` | `0x11` | Unused |
| `0x16` | 1 | `XoffChar` | `0x13` | Unused |
| `0x17` | 1 | `ErrorChar` | `0x00` | Unused |
| `0x18` | 1 | `EofChar` | `0x00` | Unused |
| `0x19` | 1 | `EvtChar` | `0x00` | Unused |
| `0x1A` | 2 | `wReserved1` | `0` | Padding (total `sizeof(DCB) = 28`) |

**Exact `DCB.fFlags` (`DWORD` at offset `0x08`) Bit Layout:**

| Bit(s) | Mask | Field | Value | Why |
| --- | --- | --- | --- | --- |
| 0 | `0x00000001` | `fBinary` | **`1`** | Required `TRUE` on Win32; enables raw binary stream |
| 1 | `0x00000002` | `fParity` | `0` | No parity checking |
| 2 | `0x00000004` | `fOutxCtsFlow` | `0` | No CTS hardware flow control |
| 3 | `0x00000008` | `fOutxDsrFlow` | `0` | No DSR hardware flow control |
| 4..5 | `0x00000030` | `fDtrControl` | **`0`** (`DTR_CONTROL_DISABLE`) | **CRITICAL:** Prevents ESP32-P4 auto-reset |
| 6 | `0x00000040` | `fDsrSensitivity` | `0` | Ignore DSR modem line |
| 7 | `0x00000080` | `fTXContinueOnXoff` | `0` | Software flow control off |
| 8 | `0x00000100` | `fOutX` | `0` | No XON/XOFF TX flow control (frames contain `0x11`/`0x13`!) |
| 9 | `0x00000200` | `fInX` | `0` | No XON/XOFF RX flow control |
| 10 | `0x00000400` | `fErrorChar` | `0` | No error byte substitution |
| 11 | `0x00000800` | `fNull` | **`0`** | **CRITICAL:** Do NOT strip `0x00` bytes from binary frames! |
| 12..13 | `0x00003000` | `fRtsControl` | **`0`** (`RTS_CONTROL_DISABLE`) | **CRITICAL:** Prevents ESP32-P4 auto-reset |
| 14 | `0x00004000` | `fAbortOnError` | `0` | Do not stall handle on transient line status flags |
| 15..31 | `0xFFFF8000` | `fDummy2` | `0` | Reserved |

Setting `mov dword ptr [rbp + dcb.fFlags], 1` sets `fBinary = 1` and zeroes every other flag simultaneously, guaranteeing `DTR_CONTROL_DISABLE`, `RTS_CONTROL_DISABLE`, `fNull = 0`, and zero flow-control interference.

### 3.3 `COMMTIMEOUTS` Structure (Exact Offsets & Recommended Values)

Apply with `SetCommTimeouts(hCom, &timeouts)` (`sizeof(COMMTIMEOUTS) = 20` bytes):

| Offset | Size | Field | Recommended Value (ms) | Rationale |
| --- | --- | --- | --- | --- |
| `0x00` | 4 | `ReadIntervalTimeout` | `50` | Returns promptly if USB packet stream pauses mid-read |
| `0x04` | 4 | `ReadTotalTimeoutMultiplier` | `0` | Constant per-call timeout regardless of buffer length |
| `0x08` | 4 | `ReadTotalTimeoutConstant` | `250` | Keeps `ReadFile` responsive to user Cancel / outer deadline (`1500–3000 ms`) |
| `0x0C` | 4 | `WriteTotalTimeoutMultiplier` | `0` | Commands are short (`<= 161` bytes) |
| `0x10` | 4 | `WriteTotalTimeoutConstant` | `1000` | Detects USB unplug / stalled host driver within 1 second |

Call `PurgeComm(hCom, PURGE_RXCLEAR | PURGE_TXCLEAR)` (`0x0000000C`) before sending your initial `HELLO`.

### 3.4 Reference Windows 10 x64 MASM Port Open Sequence

```asm
; Minimal Windows 10 x64 MASM sketch (Microsoft x64 ABI: RCX, RDX, R8, R9 + 32-byte shadow space)
; Opens \\.\COMx safely without toggling DTR/RTS and configures 8N1 raw binary mode.

DCB_SIZE            EQU 28
COMMTIMEOUTS_SIZE   EQU 20
GENERIC_RW          EQU 0C0000000h
OPEN_EXISTING       EQU 3
FILE_ATTR_NORMAL    EQU 80h
PURGE_RXTX          EQU 0Ch

; Input: RCX = pointer to ANSI "\\\\.\\COM7"
; Output: RAX = HANDLE (or INVALID_HANDLE_VALUE = -1 on failure)
gtx_open_com PROC FRAME
    push    rbp
    .pushreg rbp
    mov     rbp, rsp
    .setframe rbp, 0
    sub     rsp, 128            ; shadow space (32) + stack args + DCB (28) + COMMTIMEOUTS (20)
    .allocstack 128
    .endprolog

    ; CreateFileA(lpFileName, GENERIC_READ|GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL)
    mov     edx, GENERIC_RW
    xor     r8d, r8d
    xor     r9d, r9d
    mov     dword ptr [rsp+32], OPEN_EXISTING
    mov     dword ptr [rsp+40], FILE_ATTR_NORMAL
    mov     qword ptr [rsp+48], 0
    call    CreateFileA
    cmp     rax, -1
    je      @done
    mov     [rbp-8], rax        ; save hCom

    ; SetupComm(hCom, 16384, 4096)
    mov     rcx, rax
    mov     edx, 16384
    mov     r8d, 4096
    call    SetupComm

    ; GetCommState(hCom, &dcb)  (dcb at rbp-48)
    lea     rdx, [rbp-48]
    mov     dword ptr [rdx], DCB_SIZE
    mov     rcx, [rbp-8]
    call    GetCommState
    test    eax, eax
    jz      @fail

    ; Configure 115200 8N1, fBinary=1, DTR_CONTROL_DISABLE, RTS_CONTROL_DISABLE, fNull=0
    lea     rdx, [rbp-48]
    mov     dword ptr [rdx+4],  115200
    mov     dword ptr [rdx+8],  1       ; fFlags = fBinary only (DTR=0, RTS=0, fNull=0, no flow control)
    mov     byte  ptr [rdx+18], 8       ; ByteSize = 8
    mov     byte  ptr [rdx+19], 0       ; Parity   = NOPARITY
    mov     byte  ptr [rdx+20], 0       ; StopBits = ONESTOPBIT
    mov     rcx, [rbp-8]
    call    SetCommState
    test    eax, eax
    jz      @fail

    ; SetCommTimeouts(hCom, &timeouts)  (timeouts at rbp-80)
    lea     rdx, [rbp-80]
    mov     dword ptr [rdx+0],  50      ; ReadIntervalTimeout
    mov     dword ptr [rdx+4],  0       ; ReadTotalTimeoutMultiplier
    mov     dword ptr [rdx+8],  250     ; ReadTotalTimeoutConstant
    mov     dword ptr [rdx+12], 0       ; WriteTotalTimeoutMultiplier
    mov     dword ptr [rdx+16], 1000    ; WriteTotalTimeoutConstant
    mov     rcx, [rbp-8]
    call    SetCommTimeouts
    test    eax, eax
    jz      @fail

    ; PurgeComm(hCom, PURGE_RXCLEAR | PURGE_TXCLEAR)
    mov     rcx, [rbp-8]
    mov     edx, PURGE_RXTX
    call    PurgeComm

    mov     rax, [rbp-8]
    jmp     @done

@fail:
    mov     rcx, [rbp-8]
    call    CloseHandle
    mov     rax, -1

@done:
    leave
    ret
gtx_open_com ENDP
```

### 3.5 Linux / POSIX Serial Configuration

On Linux, open `/dev/ttyACM*` with `O_RDWR | O_NOCTTY | O_NONBLOCK`, configure raw `termios` (`cfmakeraw`-equivalent: `iflag=0`, `oflag=0`, `lflag=0`, `cflag` with `CS8 | CREAD | CLOCAL`, and **clear `HUPCL`** via `cflag &= ~HUPCL` so `close()` does not drop DTR), set `B115200` speed, and **never** invoke `ioctl(TIOCMSET / TIOCMBIC / TIOCMBIS)` to toggle DTR or RTS.

---

## 4. Command Syntax & Complete Command Reference

### 4.1 Line Framing & Tokenization Rules

Every host-to-device request is a single ASCII line terminated by LF (`\n`, `0x0A`) or CRLF (`\r\n`, `0x0D 0x0A`). Canonical clients should transmit `\n`.

- **Two valid command forms:**
  1. **Explicit request ID (recommended):**
     ```text
     !GTX <req_id> <CMD> [args...]\n
     ```
     `<req_id>` is an unsigned 32-bit decimal integer (`0`..`4294967295`, digits `0-9` only, max 10 digits). The firmware echoes `<req_id>` verbatim in the binary response header so the client can reject stale or out-of-sync frames.
  2. **Shorthand form:**
     ```text
     !GTX <CMD> [args...]\n
     ```
     Implicitly assigns `req_id = 0`.
- **Maximum line length:** `kMaxCmdLine = 160` bytes **excluding** `\r` and `\n`. Any `!GTX` line longer than 160 bytes is rejected with `ERROR`, `status = BAD_REQ (0x04)`, `req_id = 0`, payload `"BAD_REQ: line too long"`.
- **Delimiter & token rules:**
  - Tokens are separated by one or more ASCII spaces (`0x20`) or horizontal tabs (`0x09`).
  - Up to `8` tokens are parsed; commands are **case-sensitive UPPERCASE**.
  - If the second token consists entirely of ASCII digits (`0-9`), it is always parsed as `req_id`; values `> 4294967295` return `BAD_REQ: invalid req_id` with `req_id = 0`.
  - Embedded NUL bytes (`0x00`) inside a `!GTX` line are rewritten to `0x01` by the firmware line reader, causing the command to fail validation with `BAD_REQ`.
  - Lines not starting with `!GTX` are ignored by the `!GTX` protocol engine (do **not** send legacy `!GT<c>` single-character diagnostic commands from a companion client).
- **Half-duplex rule:** The firmware command queue holds at most `4` commands. Companion clients **must** operate strictly half-duplex (send one command, read its complete binary frame, then send the next command).

### 4.2 Summary of All 10 Commands

| Command | Syntax | Protocol | Works During Capture? | Works Without SD? | Success `msg_type` | Description |
| --- | --- | --- | --- | --- | --- | --- |
| `HELLO` | `!GTX <id> HELLO [proto_ver]` | v1 & v2 | Yes | Yes | `0x01` (`HELLO`) | Handshake, capability exchange, enter quiet mode, negotiate v1 (`1`) or v2 (`2`) |
| `STATUS` | `!GTX <id> STATUS` | v1 & v2 | Yes | Yes | `0x02` (`STATUS`) | Live device status (capture, SD, battery, epoch, session count) |
| `LIST` | `!GTX <id> LIST [cursor]` | v1 & v2 | No (`BUSY`) | No (`NO_SD`) | `0x03` (`LIST`) | Paginated list of saved sessions (newest first) |
| `SESSION` | `!GTX <id> SESSION <id8>` | v1 & v2 | No (`BUSY`) | No (`NO_SD`) | `0x04` (`SESSION`) | Detailed metadata for one 8-digit session |
| `FILES` | `!GTX <id> FILES <id8> [cursor]` | v1 & v2 | No (`BUSY`) | No (`NO_SD`) | `0x05` (`FILES`) | Paginated canonical file inventory for one session |
| `ROOT` | `!GTX <id> ROOT [cursor]` | v1 & v2 | No (`BUSY`) | No (`NO_SD`) | `0x06` (`ROOT`) | Paginated root `EVP_*.WAV` / `EVID_*.BMP` evidence list |
| `READ` | `!GTX <id> READ <file_id> <offset> <length> [etag]` | v1 & v2 | No (`BUSY`) | No (`NO_SD`) | `0x07` (`DATA`) | Read `0..4096` bytes at `<offset>` with optional ETag check |
| `DEL_FINDING` | `!GTX <id> DEL_FINDING <hunt8> <elapsed_s> <log_crc32>` | **v2 only** | No (`BUSY`) | No (`NO_SD`) | `0x08` (`ACK`) | Delete a single finding after mandatory local Tab5 confirmation (30 s window) |
| `CANCEL` | `!GTX <id> CANCEL` | v1 & v2 | Yes | Yes | `0x08` (`ACK`) | Abort active transfer or pending `DEL_FINDING` confirmation; keep session open |
| `BYE` | `!GTX <id> BYE` | v1 & v2 | Yes | Yes | `0x08` (`ACK`) | Abort any pending `DEL_FINDING`, reset negotiated version to `1`, exit quiet mode |

### 4.3 Detailed Command Semantics

#### `HELLO [proto_ver]`
- `proto_ver` (optional decimal uint32, default `1`): protocol version requested by the client (`1` or `2`).
- **Unsupported version:** Any value other than `1` or `2` (including `0`, `3`, `99`, or non-numeric tokens such as `abc`) returns `ERROR` with `status = UNSUPPORTED_VER (0x09)`, `arg0 = 2` (highest supported version), `arg1 = client_ver` (`0` if non-numeric), payload `"UNSUPPORTED_VER: supported proto=1,2"`, **without changing the currently negotiated protocol version**.
- **v1 (`HELLO` or `HELLO 1`):**
  - If a v2 `DEL_FINDING` confirmation is pending, firmware first cancels it (`capture::cancelDelete()`), transmits `ERROR / CANCELED (0x08)` (with `proto_ver = 2`) for the original `DEL_FINDING` `req_id`, resets negotiated version to `1`, and then transmits the v1 `HELLO` reply.
  - Returns `HELLO (0x01)` with frame header `proto_ver = 1`, `arg0 = 1`, `arg1 = 4096`, `proto=1`, and `caps=READONLY,RESUME,PAGINATE,CRC32,DELETE_V2`.
- **v2 (`HELLO 2`):**
  - Switches the session to protocol v2.
  - Returns `HELLO (0x01)` with frame header `proto_ver = 2` (offset `4` = `0x02`), `arg0 = 2`, `arg1 = 4096`, `proto=2`, and `caps=RESUME,PAGINATE,CRC32,DELETE_V2` (`READONLY` omitted).
  - All subsequent replies during the v2 session carry `proto_ver = 2` at offset `4` until reset to `1` by `BYE`, USB disconnect, idle timeout, or a new v1 `HELLO`/`HELLO 1`.
- On success: marks the USB session connected, activates quiet mode, and transitions the Tab5 UI banner from `Hidden`/`Disconnected` to `"Computer connected"`.

#### `STATUS`
- Takes `0` arguments.
- Updates session activity timestamp (can be used as a keepalive every 8–10 seconds).
- Returns `STATUS (0x02)` with `arg0 = storage_epoch`, `arg1 = cached_session_count`, and key=value payload (Section 5.5).

#### `LIST [cursor]`
- `cursor` (optional decimal uint32, default `0`): 0-based index into the descending-sorted list of valid sessions under `/sdcard/GT/` (directories with 8-digit non-zero names containing regular file `LOG.CSV` or `LOG.BAK`; up to `256` sessions).
- Sessions are sorted **newest-first** (descending numeric session ID).
- Returns `LIST (0x03)` with `arg0 = storage_epoch`.
- **Pagination:** If adding the next TSV row would exceed `4096` bytes, firmware stops, sets `FLAG_MORE_CHUNKS (0x02)` in `flags`, and sets `arg1 = next_cursor`. Otherwise `FLAG_MORE_CHUNKS` is `0` and `arg1 = 0`.
- An empty SD card (or missing `GT/` directory) is **not** an error: returns `LIST` with `status = OK`, `payload_len = 0`, `arg1 = 0`, `FLAG_MORE_CHUNKS = 0`.

#### `SESSION <id8>`
- `<id8>`: strictly 8 ASCII digits (`00000001`..`99999999`; `00000000` and non-8-digit strings return `BAD_REQ`).
- Returns `NOT_FOUND (0x03)` if `GT/<id8>` does not exist or is not a directory.
- Inspects `LOG.CSV` (falling back to `LOG.BAK` for `status=backup_only`), counts deduplicated starred seconds from `STARS.TXT` (falling back to `STARS.BAK` if `STARS.TXT` is missing or 0 bytes), and sums regular file counts and byte sizes across `LOG.*`, `STARS.*`, legacy root media, and `M00`..`M47`.
- Returns `SESSION (0x04)` with `arg0 = storage_epoch`, `arg1 = file_count`.

#### `FILES <id8> [cursor]`
- `<id8>`: strictly 8 ASCII digits (`00000001`..`99999999`).
- `cursor` (optional decimal uint32, default `0`): 0-based file index for pagination.
- Enumerates allowlisted regular files in **strict deterministic canonical order**:
  1. Session metadata files (in fixed order, if present): `LOG.CSV`, `LOG.BAK`, `STARS.TXT`, `STARS.BAK`.
  2. Legacy session-root media (`GT/<id8>/<nnnnn>.<EXT>`, `EXT ∈ {BMP, GRD, RGB, WAV}` — up to `1024` files), sorted by `(elapsed_s ASC, ext_order ASC)`.
  3. Bucketed media directories `M00` through `M47` in ascending bucket order; within each bucket (`<nnnnn>.<EXT>`, `EXT ∈ {BMP, GRD, RG1..RG8, RGB, WAV}` — up to `1024` files per bucket), sorted by `(elapsed_s ASC, ext_order ASC)` where `ext_order` is alphabetical: `BMP, GRD, RG1, RG2, RG3, RG4, RG5, RG6, RG7, RG8, RGB, WAV`.
- Returns `FILES (0x05)` with `arg0 = storage_epoch`, `arg1 = next_cursor` (`0` when `FLAG_MORE_CHUNKS == 0`).

#### `ROOT [cursor]`
- `cursor` (optional decimal uint32, default `0`): 0-based index into allowlisted root evidence files (`EVP_*.WAV`, `EVID_*.BMP`, up to `256` entries) sorted **descending lexicographically** (newest timestamp filename first).
- Returns `ROOT (0x06)` with `arg0 = storage_epoch`, `arg1 = next_cursor` (`0` when `FLAG_MORE_CHUNKS == 0`).

#### `READ <file_id> <offset> <length> [etag]`
- `<file_id>`: stateless allowlisted identifier (Section 4.4). Invalid syntax returns `BAD_REQ (0x04)`.
- `<offset>`: unsigned decimal uint32 byte offset (`0 .. file_size`).
  - `offset > file_size` returns `BAD_RANGE (0x06)` with `arg0 = offset`, `arg1 = file_size`.
  - `offset == file_size` is valid and returns a `0`-byte `DATA` frame with `FLAG_EOF (0x01)` set (useful for zero-byte files or ETag re-validation).
- `<length>`: unsigned decimal uint32 bytes requested (`0 .. 4096`).
  - `length > 4096` returns `TOO_LARGE (0x0A)` with `arg0 = length`, `arg1 = 4096`.
- `[etag]` (optional): exactly 8 hexadecimal digits (`0-9`, `A-F`, or `a-f`; case-insensitive input).
  - If the file no longer exists when `etag` was supplied: returns `STALE (0x05)` with `arg0 = expected_etag`, `arg1 = 0`.
  - If the current ETag differs from `etag` (file modified or microSD remounted): returns `STALE (0x05)` with `arg0 = expected_etag`, `arg1 = actual_etag`.
  - If `etag` was omitted and file does not exist: returns `NOT_FOUND (0x03)`.
- **On-device child Cancel:** If the user tapped the `"Cancel"` button on the Tab5 screen banner, the next `READ` returns `CANCELED (0x08)` with payload `"CANCELED: canceled on device"` and closes the cached file handle.
- **File size limit:** Files larger than `4,294,967,295` bytes (`4 GiB - 1`) return `TOO_LARGE (0x0A)`.
- **Success:** Returns `DATA (0x07)` with `arg0 = offset`, `arg1 = file_size`, `payload_len = min(length, file_size - offset)`, raw file bytes in `payload`, and `FLAG_EOF (0x01)` set iff `offset + payload_len == file_size`.
- Firmware keeps a single read-only `FILE*` cached for sequential `O(1)` reads while `(file_id, storage_epoch, etag, file_size)` match, automatically closing at EOF, `CANCEL`, `BYE`, `STALE`, capture start, SD unmount, or idle timeout.

#### `DEL_FINDING <hunt8> <elapsed_s> <log_crc32>` *(Protocol v2 only)*
Deletes **one** single finding (clearing its trigger bits & media flags in `LOG.CSV`, removing its star from `STARS.TXT` if starred, and deleting only that finding's verified `.GRD`/`.RGB`/`.RG1..RG8`/`.BMP`/`.WAV` media files) while keeping all sensor reading rows, all other findings, other findings' stars and media, other hunts, and root evidence intact.

- **Refusal in v1:** If negotiated protocol version is `1`, returns `ERROR / BAD_REQ (0x04)` with exact payload `"BAD_REQ: DEL_FINDING requires protocol v2"` and `proto_ver = 1`.
- **Strict argument validation (rejects with `BAD_REQ (0x04)`):**
  - Requires **exactly 3 arguments** (no extra trailing tokens).
  - `<hunt8>`: exact 8 decimal digits `[0-9]{8}`, non-zero (`00000001`..`99999999`), not `00000000` or `UINT32_MAX`, no paths, slashes, wildcards, or filenames.
  - `<elapsed_s>`: strict decimal digits `[0-9]+`, strictly `< 28800` (`0..28799`). Explicitly rejects `4294967295` (`WholeSession` / `UINT32_MAX`), negative/signed values, paths, wildcards, and filenames.
  - `<log_crc32>`: exact **8 uppercase hex digits** `[0-9A-F]{8}` (rejects lowercase `a-f`!) giving the IEEE 802.3 CRC-32 over the exact current bytes of `GT/<hunt8>/LOG.CSV` including line endings.
- **Preconditions (evaluated before displaying the confirmation modal):**
  - Pending USB delete or active local Review delete modal → `BUSY (0x01)` (does **not** cancel an already-pending confirmation).
  - Active capture hunt → `BUSY (0x01)`.
  - Completed memory-only **`1 min test`** results shown in Review → `BUSY (0x01)` (`"BUSY: memory-only test in Review"`). Firmware refuses **before** opening the saved hunt, so the unsaved test findings and their stars stay intact.
  - microSD not mounted (or the physical card probe fails) → `NO_SD (0x02)`.
  - Firmware closes any cached read-only `FILE*` handle before inspecting or changing the hunt.
  - Missing hunt directory or missing `LOG.CSV` → `NOT_FOUND (0x03)`.
  - Current on-disk `LOG.CSV` IEEE 802.3 CRC-32 `!= <log_crc32>` (or SD remounted / changed) → `STALE (0x05)` (`arg0 = expected_crc`, `arg1 = actual_crc`).
  - Damaged, incomplete/interrupted log (`!complete`), or unrecovered `LOG.BAK` / `LOG.TMP` → `BAD_REQ (0x04)` (or `IO_ERR (0x07)` on disk I/O error).
  - No finding recorded at `<elapsed_s>` → `NOT_FOUND (0x03)`.
- **Mandatory on-device confirmation UX & single-reply rule:**
  - Firmware **NEVER** sends an intermediate `ACK`. It runs the existing Review preview pipeline (`capture::previewDelete`), keeps both the 60 FPS UI and the USB worker responsive, and **suspends the normal 15-second USB idle timeout** while confirmation is pending.
  - A centered modal overlay opens on the Tab5 touchscreen (blocking accidental touches to underlying screen controls) displaying:
    - Hunt number (`Hunt #00000001`),
    - Elapsed time (`MM:SS (<elapsed_s>s)`),
    - Exact file count from `DeletePreview` (`N files`),
    - Live `30`-second countdown bar,
    - Prominent default **`Cancel`** button (`>= 54 px`), and separate **`Delete finding`** button (`>= 54 px`) requiring a deliberate local tap.
  - **Fresh-tap rule:** each confirmation request carries a monotonic non-zero sequence number. **`Delete finding`** is accepted only for a fresh single-finger press that lands **after** that exact modal has been drawn **and** every finger has left the screen since. A finger already down when the modal appears, a held finger, a second finger while another is down, or a queued tap aimed at an earlier request is ignored. **`Cancel`** is always available immediately.
  - **Concurrent commands while confirmation is pending:**
    - `STATUS` continues to work cleanly and reports `transfer=busy` for the whole confirmation and commit, even when the preceding `READ` reached EOF (the copy-complete settle timer does not run while a delete is pending).
    - Repeated `DEL_FINDING` or any data command (`LIST`, `SESSION`, `FILES`, `ROOT`, `READ`) immediately replies `BUSY (0x01)` for the new `req_id` **without** canceling the pending confirmation.
    - USB `CANCEL`: cancels confirmation, emits `CANCELED (0x08)` (`proto_ver = 2`) for the original `DEL_FINDING` `req_id`, then emits `ACK` (`proto_ver = 2`) for the `CANCEL` `req_id`.
    - `BYE` or `HELLO 1`: cancels confirmation, emits `CANCELED (0x08)` (`proto_ver = 2`) for the original `DEL_FINDING` `req_id`, resets version to `1`, then emits `BYE` `ACK` / `HELLO 1` reply (`proto_ver = 1`).
    - USB disconnect: cancels confirmation and resets version to `1`.
    - Active capture start: cancels confirmation and emits `BUSY (0x01)` (`proto_ver = 2`) for the original `DEL_FINDING` `req_id`.
    - SD card removal or `storage_epoch` change: cancels confirmation and emits `NO_SD (0x02)` or `STALE (0x05)` (`proto_ver = 2`).
    - Physical card probe (about every `200 ms` while pending, and again immediately before the commit): a pulled card is detected without waiting for another SD operation → `NO_SD (0x02)`; a **different** card (identity = partition table/disk ID + volume serial/geometry), even one holding the same hunt number with an identical `LOG.CSV`, → `STALE (0x05)`. Neither card is changed.
    - Local tap on **`Cancel`** or 30 s timeout: cancels confirmation and emits `CANCELED (0x08)` (`proto_ver = 2`) for the original `DEL_FINDING` `req_id`.
  - **Commit after local tap on `Delete finding`:**
    - Firmware rechecks `DeletePreview`, SD mount, `storage_epoch`, exact on-disk `LOG.CSV` CRC-32, and the physical card identity, closes any cached USB `FILE*` handle again, and commits atomically via `capture::confirmDelete`.
    - On success: increments `storage_epoch` **exactly once** (media + `LOG.CSV` + `STARS.TXT` together), refreshes cached hunt & Review UI, and sends **ONE single final reply** with the original `DEL_FINDING` `req_id`: empty `ACK` (`proto_ver = 2`, `msg_type = 0x08`, `status = 0x00`, `payload_len = 0`, `arg0 = 0`, `arg1 = 0`).
    - On commit failure the status comes from the card task's typed result (never from error text): `STALE (0x05)` if `LOG.CSV` or the verified files changed after the tap (all media stay), `NO_SD (0x02)` if the card is gone, `NOT_FOUND (0x03)`, `BAD_REQ (0x04)`, or `IO_ERR (0x07)`.
    - If the finding's media and the rewritten `LOG.CSV` were committed but the `STARS.TXT` update failed, the reply is `IO_ERR (0x07)` (or `NO_SD (0x02)`), **never** `ACK`. The updated `LOG.CSV` stays (Review ignores a star on a deleted row), and the pending star update is retried only on the same card; it is dropped if a different card is detected.
- **Client timing & no-auto-retry rule:**
  - Companion clients MUST wait up to **`45` seconds** (`30 s` local confirmation window + up to `15 s` SD log rewrite margin) for the single final `DEL_FINDING` frame.
  - Companion clients MUST **NEVER auto-retry** `DEL_FINDING` on timeout, CRC error, `STALE`, `BUSY`, or `CANCELED`. On timeout or user abort, re-read `LOG.CSV` / `SESSION` to verify current state before prompting the user again.
  - Before sending `DEL_FINDING`, clients MUST verify the `HELLO 2` reply: header `proto_ver = 2`, payload `proto=2`, `device=GhostTrap-Tab5`, a non-empty `id`, and the exact capability token `DELETE_V2`. Clients MUST treat only a v2 `ACK` with `status = 0x00`, the matching `req_id`, `payload_len = 0`, `arg0 = 0` and `arg1 = 0` as success; any other frame (for example a v1 `ACK`) is an error.

#### `CANCEL`
- Takes `0` arguments.
- If a v2 `DEL_FINDING` confirmation is pending (not yet committing), cancels it (`capture::cancelDelete()`) and sends `ERROR / CANCELED (0x08)` (`proto_ver = 2`) for the original `DEL_FINDING` `req_id` **before** sending `CANCEL`'s `ACK`.
- Closes any open cached file handle, clears pending UI cancel state, resets `transfer` to `idle`, resets banner progress to `"Computer connected"`, and returns `ACK (0x08)` (`payload_len = 0, arg0 = 0, arg1 = 0`).

#### `BYE`
- Takes `0` arguments.
- If a v2 `DEL_FINDING` confirmation is pending (not yet committing), cancels it (`capture::cancelDelete()`) and sends `ERROR / CANCELED (0x08)` (`proto_ver = 2`) for the original `DEL_FINDING` `req_id`.
- Resets negotiated protocol version to `1`, closes any open cached file handle, marks session disconnected, exits quiet mode (resuming `[TAB5-LIVE]` / `[TAB5-WIFI]` / `[TAB5-BLE]` / `[TRACE]`), shows the `"Computer disconnected"` toast (~3 s), and returns `ACK (0x08)` (`proto_ver = 1`, `payload_len = 0, arg0 = 0, arg1 = 0`).

### 4.4 Stateless Allowlisted `file_id` Grammar

The Tab5 never accepts arbitrary filesystem paths. Every `file_id` is validated against a strict stateless allowlist before any `stat()` or `fopen()` call:

- **Global character & length constraints:**
  - Total length: `6 <= len <= 72` bytes.
  - Every byte MUST be printable ASCII `0x21..0x7E` (no spaces, tabs, control characters, NUL, or non-ASCII).
  - Backslash `\` (`0x5C`) is **forbidden**.
  - The substring `..` is **forbidden** anywhere in `file_id`.
- **Two allowed namespaces (strictly case-sensitive):**

```abnf
file-id       = session-file / root-file

session-file  = "S/" session-id8 "/" ( aux-file / bucket-media / legacy-media )
session-id8   = 8DIGIT                     ; numeric value MUST be >= 00000001
aux-file      = "LOG.CSV" / "LOG.BAK" / "STARS.TXT" / "STARS.BAK"
bucket-media  = "M" bucket-num "/" 5DIGIT "." bucket-ext
bucket-num    = ("0"-"3" DIGIT) / ("4" "0"-"7")   ; M00 .. M47 (10-min buckets, 0..8h)
bucket-ext    = "BMP" / "GRD" / "RGB" / "WAV"
              / "RG1" / "RG2" / "RG3" / "RG4" / "RG5" / "RG6" / "RG7" / "RG8"
legacy-media  = 5DIGIT "." legacy-ext
legacy-ext    = "BMP" / "GRD" / "RGB" / "WAV"     ; RG1..RG8 NOT allowed in legacy root

root-file     = "R/" ( evp-file / evid-file )     ; no "/" after "R/", filename len 9..63
evp-file      = "EVP_"  1*stem-char ".WAV"        ; min len 9  (e.g., "EVP_1.WAV")
evid-file     = "EVID_" 1*stem-char ".BMP"        ; min len 10 (e.g., "EVID_1.BMP")
stem-char     = ALPHA / DIGIT / "_" / "-"         ; A-Z, a-z, 0-9, '_', '-'
```

**On-card path mapping (and recommended local save path):**
- `S/<id8>/<rest>` → `GT/<id8>/<rest>` (e.g., `S/00000007/M00/00012.WAV` → `GT/00000007/M00/00012.WAV`)
- `R/<name>` → `<name>` at the archive root (e.g., `R/EVP_20261212_235500.WAV` → `EVP_20261212_235500.WAV`)

**Examples of rejected `file_id` values (all return `BAD_REQ`):**
- `S/00000000/LOG.CSV` (session ID zero)
- `S/00000007/M48/00001.WAV` (bucket > 47)
- `S/00000007/00001.RG1` (`RG1`..`RG8` only valid under `M00`..`M47`)
- `S/00000007/log.csv` (lowercase)
- `S/00000007/../00000001/LOG.CSV` (path traversal)
- `R/EVP_.WAV` (empty stem)
- `R/OTHER.TXT` (not `EVP_*.WAV` or `EVID_*.BMP`)

---

## 5. Binary Response Frame & Payload Schemas

### 5.1 Exact Binary Frame Layout (Little-Endian)

Every Tab5 response (both `OK` and `ERROR`) is wrapped in the exact same binary frame:

| Offset | Size | Type | Endian | Field | Description |
| --- | --- | --- | --- | --- | --- |
| `0` | 4 | `uint32` | LE | `magic` | Sync magic: `0x01585447` LE → wire bytes **`47 54 58 01`** (`'G'`, `'T'`, `'X'`, `0x01`) |
| `4` | 1 | `uint8` | — | `proto_ver` | Negotiated protocol version: `0x01` (`1`, v1 read-only) or `0x02` (`2`, v2 session) |
| `5` | 1 | `uint8` | — | `msg_type` | Response message type (`0x01..0x08`, `0x7F`) |
| `6` | 1 | `uint8` | — | `status` | Result status code (`0x00..0x0A`) |
| `7` | 1 | `uint8` | — | `flags` | Bitmask (Section 5.4) |
| `8` | 4 | `uint32` | LE | `req_id` | Echoed request ID (`0` if shorthand or parse error before `req_id`) |
| `12` | 4 | `uint32` | LE | `payload_len` | Payload byte count `N` (`0 .. 4096`) |
| `16` | 4 | `uint32` | LE | `arg0` | Command/error-specific parameter 0 |
| `20` | 4 | `uint32` | LE | `arg1` | Command/error-specific parameter 1 |
| `24` | `N` | `uint8[N]` | — | `payload` | `N` payload bytes (`N = payload_len`) |
| `24 + N` | 4 | `uint32` | LE | `frame_crc32` | IEEE 802.3 CRC-32 computed over bytes `0 .. (24 + N - 1)` |

- **Header size:** `24` bytes (`kHeaderSize`)
- **CRC trailer size:** `4` bytes (`kCrcSize`)
- **Max payload:** `4096` bytes (`kMaxPayload`)
- **Minimum frame size:** `28` bytes (`N = 0`)
- **Maximum frame size:** `4124` bytes (`24 + 4096 + 4`, `kMaxFrameSize`)

### 5.2 `msg_type` Table

| Code | Name | Associated Command(s) |
| --- | --- | --- |
| `0x01` | `HELLO` | `HELLO` (on `OK`) |
| `0x02` | `STATUS` | `STATUS` (on `OK`) |
| `0x03` | `LIST` | `LIST` (on `OK`) |
| `0x04` | `SESSION` | `SESSION` (on `OK`) |
| `0x05` | `FILES` | `FILES` (on `OK`) |
| `0x06` | `ROOT` | `ROOT` (on `OK`) |
| `0x07` | `DATA` | `READ` (on `OK`) |
| `0x08` | `ACK` | `CANCEL`, `BYE`, `DEL_FINDING` (on `OK`, always empty payload) |
| `0x7F` | `ERROR` | Any command when `status != 0x00` |

### 5.3 `status` Code Table

| Code | Name | Meaning | Client Action |
| --- | --- | --- | --- |
| `0x00` | `OK` | Success | Process payload |
| `0x01` | `BUSY` | Hunt capture active, local Review delete modal open, another `DEL_FINDING` pending, or memory-only test results in Review | Inform user; do not retry tight loop |
| `0x02` | `NO_SD` | microSD card is not mounted (`FLAG_SD_MOUNTED = 0`) | Prompt user to check/insert microSD card |
| `0x03` | `NOT_FOUND` | Session directory, requested file, or target finding at `<elapsed_s>` does not exist | Skip / report missing item |
| `0x04` | `BAD_REQ` | Malformed/unknown command, v1 `DEL_FINDING` refusal, invalid args/lowercase CRC, damaged/incomplete log or unrecovered `LOG.BAK`/`LOG.TMP` | Fix request or inform user; do not blindly retry |
| `0x05` | `STALE` | File changed/vanished, SD remounted (ETag mismatch), or `LOG.CSV` CRC-32 mismatch on `DEL_FINDING` | Re-query `FILES`/`LOG.CSV` and refresh state; never auto-retry `DEL_FINDING` |
| `0x06` | `BAD_RANGE` | `READ` `offset > file_size` | Clamp/re-query file metadata or restart from offset `0` |
| `0x07` | `IO_ERR` | microSD read/stat/readdir or delete commit I/O failure (`FLAG_SD_MOUNTED = 0` when unmounted) | Abort operation and tell user to check memory card |
| `0x08` | `CANCELED` | User tapped **Cancel** on Tab5 banner/modal, 30 s confirmation timed out, or host sent `CANCEL`/`BYE`/`HELLO 1` | Stop gracefully; never auto-retry `DEL_FINDING` |
| `0x09` | `UNSUPPORTED_VER` | Client `HELLO` protocol version is not `1` or `2` (or non-numeric) | Report incompatible firmware/client version; current negotiated version is unchanged |
| `0x0A` | `TOO_LARGE` | `READ` `length > 4096` or file size `> 4 GiB - 1` | Clamp chunk size to `max_chunk` (`4096`) |

### 5.4 `flags` Bitmask

| Bit | Mask | Constant | Semantics |
| --- | --- | --- | --- |
| 0 | `0x01` | `FLAG_EOF` | Set on `DATA` when `offset + payload_len == file_size` |
| 1 | `0x02` | `FLAG_MORE_CHUNKS` | Set on `LIST`, `FILES`, `ROOT` when another page exists at `cursor = arg1` |
| 2 | `0x04` | `FLAG_CAPTURE_ACTIVE` | `1` while a Ghost Trap hunt capture is currently active |
| 3 | `0x08` | `FLAG_SD_MOUNTED` | `1` while the microSD card is mounted (forced to `0` on `IO_ERR`) |
| 4..7 | `0xF0` | *(reserved)* | Always `0` in v1; clients MUST mask/ignore unknown upper bits |

### 5.5 `arg0` and `arg1` Semantics Matrix

| `msg_type` | `status` | `arg0` | `arg1` |
| --- | --- | --- | --- |
| `HELLO (0x01)` | `OK (0x00)` | `proto_ver` (`1` or `2`) | `max_chunk` (`4096`) |
| `STATUS (0x02)` | `OK (0x00)` | `storage_epoch` | `session_count` |
| `LIST (0x03)` | `OK (0x00)` | `storage_epoch` | `next_cursor` (`0` if `FLAG_MORE_CHUNKS == 0`) |
| `SESSION (0x04)` | `OK (0x00)` | `storage_epoch` | `file_count` |
| `FILES (0x05)` | `OK (0x00)` | `storage_epoch` | `next_cursor` (`0` if `FLAG_MORE_CHUNKS == 0`) |
| `ROOT (0x06)` | `OK (0x00)` | `storage_epoch` | `next_cursor` (`0` if `FLAG_MORE_CHUNKS == 0`) |
| `DATA (0x07)` | `OK (0x00)` | `offset` (bytes) | `file_size` (total file bytes) |
| `ACK (0x08)` | `OK (0x00)` | `0` | `0` |
| `ERROR (0x7F)` | `UNSUPPORTED_VER (0x09)` | `2` (highest supported version) | `client_ver` (`0` if non-numeric) |
| `ERROR (0x7F)` | `TOO_LARGE (0x0A)` (length) | `req_len` | `4096` (`max_chunk`) |
| `ERROR (0x7F)` | `STALE (0x05)` | `expected_etag` / `expected_log_crc32` (or `0`) | `actual_etag` / `actual_log_crc32` (`0` if removed) |
| `ERROR (0x7F)` | `BAD_RANGE (0x06)` | `offset` | `file_size` |
| `ERROR (0x7F)` | All other errors | `0` | `0` |

### 5.6 Exact Payload Schemas

All text payloads use LF (`\n`, `0x0A`) line endings and are **not** NUL-terminated on the wire.

#### `HELLO` Payload (`key=value\n`)
**Protocol v1 (`HELLO` / `HELLO 1`):**
```text
proto=1
fw=1.1.0
device=GhostTrap-Tab5
id=TAB5-AABBCCDDEEFF
max_chunk=4096
caps=READONLY,RESUME,PAGINATE,CRC32,DELETE_V2
```
**Protocol v2 (`HELLO 2`):**
```text
proto=2
fw=1.1.0
device=GhostTrap-Tab5
id=TAB5-AABBCCDDEEFF
max_chunk=4096
caps=RESUME,PAGINATE,CRC32,DELETE_V2
```
- `id`: `"TAB5-"` followed by 12 uppercase hex digits derived from the ESP32-P4 eFuse MAC address.
- `caps`: comma-separated ASCII capability tokens. `DELETE_V2` advertises support for explicit `HELLO 2` negotiation and confirmed `DEL_FINDING`. `READONLY` is present in v1 and omitted in v2.

#### `STATUS` Payload (`key=value\n`)
```text
capture=0
sd=1
batt_pct=84
batt_mv=8120
sessions=7
epoch=1
transfer=idle
uptime_s=412
```
- `capture`: `0` or `1`.
- `sd`: `0` or `1`.
- `batt_pct`: `0`..`100` (`0` if INA226 unavailable).
- `batt_mv`: battery voltage in millivolts (`0` if unavailable).
- `sessions`: count of saved sessions (`0` if SD not mounted).
- `epoch`: non-zero monotonic uint32 storage mount generation (starts at `1`, increments on every SD remount, never `0`).
- `transfer`: `"idle"`, `"busy"`, or `"canceled"`.
- `uptime_s`: seconds since Tab5 boot.

#### `LIST` Payload (9-Column TSV, LF-Terminated)
Each line describes one session (sorted descending by session ID):
```text
<id8>\t<log_ver>\t<start>\t<duration_s>\t<findings>\t<starred>\t<status>\t<has_bak>\t<total_bytes>\n
```
| Column | Name | Type / Format | Example |
| --- | --- | --- | --- |
| 0 | `id8` | 8-digit zero-padded decimal | `00000007` |
| 1 | `log_ver` | `GT1`, `GT2`, `GT3`, `GT4`, or `UNKNOWN` | `GT4` |
| 2 | `start` | `YYYY-MM-DD HH:MM:SS` or `-` | `2026-12-12 23:55:00` |
| 3 | `duration_s` | `uint32` decimal seconds | `60` |
| 4 | `findings` | `uint32` decimal count | `3` |
| 5 | `starred` | `uint32` deduplicated starred count | `1` |
| 6 | `status` | `complete`, `interrupted`, `backup_only`, or `damaged` | `complete` |
| 7 | `has_bak` | `0` or `1` (`LOG.BAK` present) | `1` |
| 8 | `total_bytes` | `uint64` decimal sum of allowlisted files in session | `482910` |

#### `SESSION` Payload (`key=value\n`, 14 keys)
```text
id=00000007
log_ver=GT4
start=2026-12-12 23:55:00
duration_s=60
findings=3
starred=1
status=complete
has_log=1
has_bak=1
has_stars=1
has_stars_bak=0
file_count=12
total_bytes=482910
epoch=1
```

#### `FILES` and `ROOT` Payload (6-Column TSV, LF-Terminated)
Both `FILES` and `ROOT` share the exact same 6-column TSV schema:
```text
<file_id>\t<rel_path>\t<size>\t<mtime>\t<etag>\t<kind>\n
```
| Column | Name | Type / Format | Example (`FILES` / `ROOT`) |
| --- | --- | --- | --- |
| 0 | `file_id` | Allowlisted ID passed to `READ` | `S/00000007/M00/00012.WAV` / `R/EVP_20261212_235500.WAV` |
| 1 | `rel_path` | Relative archive path | `GT/00000007/M00/00012.WAV` / `EVP_20261212_235500.WAV` |
| 2 | `size` | `uint64` decimal bytes | `160044` |
| 3 | `mtime` | `uint64` POSIX epoch seconds (`0` if unset) | `1765583700` |
| 4 | `etag` | 8 uppercase hex chars (`%08X`) | `AB4BF107` |
| 5 | `kind` | ASCII tag (see table below) | `audio` / `evp_audio` |

Valid `kind` values:
- Session metadata (`FILES`): `log` (`LOG.CSV`), `log_bak` (`LOG.BAK`), `stars` (`STARS.TXT`), `stars_bak` (`STARS.BAK`)
- Session media (`FILES`): `photo` (`.BMP`), `grid` (`.GRD`), `motion` (`.RGB`), `motion_part` (`.RG1`..`.RG8`), `audio` (`.WAV`)
- Root evidence (`ROOT`): `evp_audio` (`EVP_*.WAV`), `evid_photo` (`EVID_*.BMP`)

#### `DATA`, `ACK`, and `ERROR` Payloads
- **`DATA (0x07)`:** Raw binary bytes (`0 .. 4096` bytes) read from `[offset, offset + payload_len)`.
- **`ACK (0x08)`:** Always empty (`payload_len = 0`).
- **`ERROR (0x7F)`:** Human-readable ASCII diagnostic text formatted as `"<STATUS_NAME>: <reason>"` (max `127` bytes, not NUL-terminated; e.g., `"BUSY: capture active"`). Companion software MUST branch on the numeric `status` byte, never by parsing the English `<reason>` text.

### 5.7 Quiet Mode & Magic Resync Procedure

Before the first `!GTX` command arrives, the Tab5 periodically prints ASCII diagnostic lines to USB Serial:
- `[TAB5-LIVE] ...` and `[TRACE] ...` every 5 seconds
- `[TAB5-WIFI] ...` and `[TAB5-BLE] ...` on wireless scans
- `[TAB5-DIAG] ...` on legacy diagnostic commands

The instant the Tab5 receives a `!GTX` command line, it atomically mutes diagnostic output (`s_diag_muted = true`) and locks the USB TX mutex before transmitting any binary frame. However, bytes emitted **before** your `HELLO` reached the Tab5 may still reside in the OS RX buffer.

Therefore, every frame read **must** use a 4-byte sliding-window magic resync:
1. Scan incoming bytes until the 4-byte window equals `47 54 58 01` (`'G'`, `'T'`, `'X'`, `0x01`).
2. Read the remaining `20` header bytes (`proto_ver` through `arg1`).
3. Sanity-check `proto_ver ∈ {1, 2}` and `payload_len <= 4096`. If invalid (e.g., an accidental magic sequence inside preceding noise), discard only the first byte `'G'` (`0x47`), shift the buffered bytes left by 1, and continue scanning for `47 54 58 01`!
4. Read `payload_len + 4` bytes (`payload` + `frame_crc32`).
5. Compute IEEE 802.3 CRC-32 over the `24 + payload_len` bytes and compare against `frame_crc32`. If CRC fails, treat the frame as corrupted (discard and retry the command).
6. If `req_id != expected_req_id` (and `req_id != 0` on a parse error), discard the stale frame and continue waiting until the deadline.

---

## 6. IEEE 802.3 CRC-32, ETag Specification & Verified Test Vectors

### 6.1 IEEE 802.3 CRC-32 Algorithm (ISO-HDLC / Ethernet / ZIP)

| Parameter | Value |
| --- | --- |
| Width | 32 bits |
| Polynomial (normal / MSB-first) | `0x04C11DB7` |
| Polynomial (reflected / LSB-first) | `0xEDB88320` |
| Initial value (`init`) | `0xFFFFFFFF` |
| Reflect input (`refin`) | `true` |
| Reflect output (`refout`) | `true` |
| Final XOR (`xorout`) | `0xFFFFFFFF` |
| Standard check (`"123456789"`) | `0xCBF43926` |
| Empty check (`""`) | `0x00000000` |

> **Important for x64 MASM developers:** Do **NOT** use the Intel SSE4.2 `CRC32` hardware instruction! SSE4.2 `CRC32` implements CRC-32C (Castagnoli, polynomial `0x82F63B78`), which is **incompatible** with IEEE 802.3 (`0xEDB88320`). Use the compact 256-entry lookup table or bit-by-bit loop below.

**256-Entry Table Generation (run once at startup):**
```c
uint32_t crc32_table[256];
for (uint32_t i = 0; i < 256; i++) {
    uint32_t c = i;
    for (int b = 0; b < 8; b++) {
        c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
    }
    crc32_table[i] = c;
}
```

**Windows 10 x64 MASM Reference Implementation:**
```asm
; uint32_t gtx_crc32_ieee(const uint8_t* data /* RCX */, size_t len /* RDX */)
; Uses precomputed 256-DWORD table `g_crc32_table` (polynomial 0xEDB88320).
gtx_crc32_ieee PROC
    mov     eax, 0FFFFFFFFh
    test    rdx, rdx
    jz      @done
    lea     r8, g_crc32_table
@loop:
    movzx   r9d, byte ptr [rcx]
    xor     r9b, al
    shr     eax, 8
    xor     eax, dword ptr [r8 + r9*4]
    inc     rcx
    dec     rdx
    jnz     @loop
@done:
    not     eax
    ret
gtx_crc32_ieee ENDP
```

### 6.2 Deterministic 32-Bit ETag Specification

Every file listed by `FILES` or `ROOT` carries a deterministic 32-bit `etag` (formatted as 8 uppercase hex characters, e.g., `AB4BF107`). It is computed as IEEE 802.3 CRC-32 over the exact concatenation of four fields (no padding, no NUL terminator):

| Offset | Size | Field | Encoding |
| --- | --- | --- | --- |
| `0` | 4 | `storage_epoch` | `uint32` LE |
| `4` | 8 | `file_size` | `uint64` LE |
| `12` | 8 | `mtime` | `uint64` LE (`0` if unset/negative) |
| `20` | `L` | `file_id` | Raw ASCII bytes of `file_id` (no NUL terminator) |

Because `storage_epoch` increments every time the microSD card is mounted or remounted, swapping or reseating the card automatically invalidates all cached ETags and triggers `STALE (0x05)` on stale resume requests.

### 6.3 Verified CRC-32 & ETag Test Vectors

All test vectors below are verified byte-for-byte against the Tab5 firmware C++ implementation (`gtx_protocol.h`).

#### Vector C1 — Empty Buffer CRC-32
```gtx-vector
kind=crc32
name=empty
input_hex=
expected_crc32=00000000
```

#### Vector C2 — Standard ASCII `"123456789"` CRC-32
```gtx-vector
kind=crc32
name=123456789
input_hex=31 32 33 34 35 36 37 38 39
expected_crc32=CBF43926
```

#### Vector E1 — ETag Computation
Inputs: `storage_epoch = 1`, `file_size = 1234` (`0x04D2`), `mtime = 1765583700` (`0x693CAB54`), `file_id = "S/00000007/LOG.CSV"` (38-byte CRC input):
```gtx-vector
kind=etag
name=session7_log
storage_epoch=1
file_size=1234
mtime=1765583700
file_id=S/00000007/LOG.CSV
input_hex=
01 00 00 00 D2 04 00 00 00 00 00 00 54 AB 3C 69
00 00 00 00 53 2F 30 30 30 30 30 30 30 37 2F 4C
4F 47 2E 43 53 56
expected_etag=AB4BF107
```

### 6.4 Verified Full Wire Packet Test Vectors

#### Vector P1 — v1 `HELLO` OK Response With `DELETE_V2` Capability (149 bytes total)
- Request: `!GTX 1 HELLO 1\n`
- Header: `proto_ver=1`, `msg_type=0x01 (HELLO)`, `status=0x00 (OK)`, `flags=0x08 (SD_MOUNTED)`, `req_id=1`, `payload_len=121 (0x79)`, `arg0=1`, `arg1=4096 (0x1000)`
- Payload (`121` bytes): `proto=1\nfw=1.1.0\ndevice=GhostTrap-Tab5\nid=TAB5-AABBCCDDEEFF\nmax_chunk=4096\ncaps=READONLY,RESUME,PAGINATE,CRC32,DELETE_V2\n`
- `frame_crc32`: `0x286E83BD` (wire LE: `BD 83 6E 28`)

```gtx-vector
kind=frame
name=hello_ok
proto_ver=1
msg_type=0x01
status=0x00
flags=0x08
req_id=1
payload_len=121
arg0=1
arg1=4096
crc32=286E83BD
frame_hex=
47 54 58 01 01 01 00 08 01 00 00 00 79 00 00 00
01 00 00 00 00 10 00 00 70 72 6F 74 6F 3D 31 0A
66 77 3D 31 2E 31 2E 30 0A 64 65 76 69 63 65 3D
47 68 6F 73 74 54 72 61 70 2D 54 61 62 35 0A 69
64 3D 54 41 42 35 2D 41 41 42 42 43 43 44 44 45
45 46 46 0A 6D 61 78 5F 63 68 75 6E 6B 3D 34 30
39 36 0A 63 61 70 73 3D 52 45 41 44 4F 4E 4C 59
2C 52 45 53 55 4D 45 2C 50 41 47 49 4E 41 54 45
2C 43 52 43 33 32 2C 44 45 4C 45 54 45 5F 56 32
0A BD 83 6E 28
```

#### Vector P2 — `DATA` Chunk With `FLAG_EOF` (41 bytes total)
- Request: `!GTX 42 READ S/00000007/STARS.TXT 0 4096\n`
- Header: `proto_ver=1`, `msg_type=0x07 (DATA)`, `status=0x00 (OK)`, `flags=0x09 (SD_MOUNTED | EOF)`, `req_id=42 (0x2A)`, `payload_len=13 (0x0D)`, `arg0=0 (offset)`, `arg1=13 (file_size)`
- Payload (`13` bytes): `"Hello, Tab5!\n"`
- `frame_crc32`: `0x70ADC981` (wire LE: `81 C9 AD 70`)

```gtx-vector
kind=frame
name=data_eof
msg_type=0x07
status=0x00
flags=0x09
req_id=42
payload_len=13
arg0=0
arg1=13
crc32=70ADC981
frame_hex=
47 54 58 01 01 07 00 09 2A 00 00 00 0D 00 00 00
00 00 00 00 0D 00 00 00 48 65 6C 6C 6F 2C 20 54
61 62 35 21 0A 81 C9 AD 70
```

#### Vector P3 — `ERROR` `BUSY` During Active Capture (48 bytes total)
- Request: `!GTX 7 LIST\n` while capture is active
- Header: `proto_ver=1`, `msg_type=0x7F (ERROR)`, `status=0x01 (BUSY)`, `flags=0x0C (SD_MOUNTED | CAPTURE_ACTIVE)`, `req_id=7`, `payload_len=20 (0x14)`, `arg0=0`, `arg1=0`
- Payload (`20` bytes): `"BUSY: capture active"`
- `frame_crc32`: `0xB5069299` (wire LE: `99 92 06 B5`)

```gtx-vector
kind=frame
name=error_busy
msg_type=0x7F
status=0x01
flags=0x0C
req_id=7
payload_len=20
arg0=0
arg1=0
crc32=B5069299
frame_hex=
47 54 58 01 01 7F 01 0C 07 00 00 00 14 00 00 00
00 00 00 00 00 00 00 00 42 55 53 59 3A 20 63 61
70 74 75 72 65 20 61 63 74 69 76 65 99 92 06 B5
```

#### Vector P4 — `ACK` Minimum-Size Frame for `BYE` (28 bytes total)
- Request: `!GTX 99 BYE\n`
- Header: `proto_ver=1`, `msg_type=0x08 (ACK)`, `status=0x00 (OK)`, `flags=0x08 (SD_MOUNTED)`, `req_id=99 (0x63)`, `payload_len=0`, `arg0=0`, `arg1=0`
- Payload (`0` bytes)
- `frame_crc32`: `0x6F9EA53D` (wire LE: `3D A5 9E 6F`)

```gtx-vector
kind=frame
name=ack_bye
msg_type=0x08
status=0x00
flags=0x08
req_id=99
payload_len=0
arg0=0
arg1=0
crc32=6F9EA53D
frame_hex=
47 54 58 01 01 08 00 08 63 00 00 00 00 00 00 00
00 00 00 00 00 00 00 00 3D A5 9E 6F
```

#### Vector P5 — `ERROR` `STALE` ETag Mismatch (61 bytes total)
- Request: `!GTX 43 READ S/00000007/LOG.CSV 4096 4096 11223344\n` after file changed to ETag `AABBCCDD`
- Header: `proto_ver=1`, `msg_type=0x7F (ERROR)`, `status=0x05 (STALE)`, `flags=0x08 (SD_MOUNTED)`, `req_id=43 (0x2B)`, `payload_len=33 (0x21)`, `arg0=0x11223344`, `arg1=0xAABBCCDD`
- Payload (`33` bytes): `"STALE: file modified or remounted"`
- `frame_crc32`: `0xE548D53D` (wire LE: `3D D5 48 E5`)

```gtx-vector
kind=frame
name=error_stale
msg_type=0x7F
status=0x05
flags=0x08
req_id=43
payload_len=33
arg0=287454020
arg1=2864434397
crc32=E548D53D
frame_hex=
47 54 58 01 01 7F 05 08 2B 00 00 00 21 00 00 00
44 33 22 11 DD CC BB AA 53 54 41 4C 45 3A 20 66
69 6C 65 20 6D 6F 64 69 66 69 65 64 20 6F 72 20
72 65 6D 6F 75 6E 74 65 64 3D D5 48 E5
```

#### Vector P6 — v2 `HELLO 2` OK Response (140 bytes total)
- Request: `!GTX 1 HELLO 2\n`
- Header: `proto_ver=2` (offset `4` = `0x02`), `msg_type=0x01 (HELLO)`, `status=0x00 (OK)`, `flags=0x08 (SD_MOUNTED)`, `req_id=1`, `payload_len=112 (0x70)`, `arg0=2`, `arg1=4096 (0x1000)`
- Payload (`112` bytes): `proto=2\nfw=1.1.0\ndevice=GhostTrap-Tab5\nid=TAB5-AABBCCDDEEFF\nmax_chunk=4096\ncaps=RESUME,PAGINATE,CRC32,DELETE_V2\n`
- `frame_crc32`: `0xBB95D3A4` (wire LE: `A4 D3 95 BB`)

```gtx-vector
kind=frame
name=hello_v2_ok
proto_ver=2
msg_type=0x01
status=0x00
flags=0x08
req_id=1
payload_len=112
arg0=2
arg1=4096
crc32=BB95D3A4
frame_hex=
47 54 58 01 02 01 00 08 01 00 00 00 70 00 00 00
02 00 00 00 00 10 00 00 70 72 6F 74 6F 3D 32 0A
66 77 3D 31 2E 31 2E 30 0A 64 65 76 69 63 65 3D
47 68 6F 73 74 54 72 61 70 2D 54 61 62 35 0A 69
64 3D 54 41 42 35 2D 41 41 42 42 43 43 44 44 45
45 46 46 0A 6D 61 78 5F 63 68 75 6E 6B 3D 34 30
39 36 0A 63 61 70 73 3D 52 45 53 55 4D 45 2C 50
41 47 49 4E 41 54 45 2C 43 52 43 33 32 2C 44 45
4C 45 54 45 5F 56 32 0A A4 D3 95 BB
```

#### Vector P7 — v1 Refusal of `DEL_FINDING` (69 bytes total)
- Request (while in v1): `!GTX 50 DEL_FINDING 00000001 4 AABBCCDD\n`
- Header: `proto_ver=1`, `msg_type=0x7F (ERROR)`, `status=0x04 (BAD_REQ)`, `flags=0x08 (SD_MOUNTED)`, `req_id=50 (0x32)`, `payload_len=41 (0x29)`, `arg0=0`, `arg1=0`
- Payload (`41` bytes): `"BAD_REQ: DEL_FINDING requires protocol v2"`
- `frame_crc32`: `0x4B5A9064` (wire LE: `64 90 5A 4B`)

```gtx-vector
kind=frame
name=del_finding_v1_refused
proto_ver=1
msg_type=0x7F
status=0x04
flags=0x08
req_id=50
payload_len=41
arg0=0
arg1=0
crc32=4B5A9064
frame_hex=
47 54 58 01 01 7F 04 08 32 00 00 00 29 00 00 00
00 00 00 00 00 00 00 00 42 41 44 5F 52 45 51 3A
20 44 45 4C 5F 46 49 4E 44 49 4E 47 20 72 65 71
75 69 72 65 73 20 70 72 6F 74 6F 63 6F 6C 20 76
32 64 90 5A 4B
```

#### Vector P8 — v2 `DEL_FINDING` Confirmed Empty `ACK` (28 bytes total)
- Request (after `HELLO 2` + local tap on `Delete finding`): `!GTX 51 DEL_FINDING 00000001 4 AABBCCDD\n`
- Header: `proto_ver=2` (offset `4` = `0x02`), `msg_type=0x08 (ACK)`, `status=0x00 (OK)`, `flags=0x08 (SD_MOUNTED)`, `req_id=51 (0x33)`, `payload_len=0`, `arg0=0`, `arg1=0`
- Payload (`0` bytes)
- `frame_crc32`: `0x086E2093` (wire LE: `93 20 6E 08`)

```gtx-vector
kind=frame
name=del_finding_v2_ack
proto_ver=2
msg_type=0x08
status=0x00
flags=0x08
req_id=51
payload_len=0
arg0=0
arg1=0
crc32=086E2093
frame_hex=
47 54 58 01 02 08 00 08 33 00 00 00 00 00 00 00
00 00 00 00 00 00 00 00 93 20 6E 08
```

#### Vector P9 — v2 `DEL_FINDING` `CANCELED` Error Frame (56 bytes total)
- Request: `!GTX 52 DEL_FINDING 00000001 4 AABBCCDD\n` (user taps `Cancel` on Tab5 modal)
- Header: `proto_ver=2`, `msg_type=0x7F (ERROR)`, `status=0x08 (CANCELED)`, `flags=0x08 (SD_MOUNTED)`, `req_id=52 (0x34)`, `payload_len=28 (0x1C)`, `arg0=0`, `arg1=0`
- Payload (`28` bytes): `"CANCELED: canceled on device"`
- `frame_crc32`: `0xB5A46C46` (wire LE: `46 6C A4 B5`)

```gtx-vector
kind=frame
name=del_finding_v2_canceled
proto_ver=2
msg_type=0x7F
status=0x08
flags=0x08
req_id=52
payload_len=28
arg0=0
arg1=0
crc32=B5A46C46
frame_hex=
47 54 58 01 02 7F 08 08 34 00 00 00 1C 00 00 00
00 00 00 00 00 00 00 00 43 41 4E 43 45 4C 45 44
3A 20 63 61 6E 63 65 6C 65 64 20 6F 6E 20 64 65
76 69 63 65 46 6C A4 B5
```

#### Vector P10 — v2 `DEL_FINDING` `STALE` Log Checksum Mismatch (60 bytes total)
- Request: `!GTX 53 DEL_FINDING 00000001 4 11223344\n` when current `LOG.CSV` CRC-32 is `AABBCCDD`
- Header: `proto_ver=2`, `msg_type=0x7F (ERROR)`, `status=0x05 (STALE)`, `flags=0x08 (SD_MOUNTED)`, `req_id=53 (0x35)`, `payload_len=32 (0x20)`, `arg0=0x11223344`, `arg1=0xAABBCCDD`
- Payload (`32` bytes): `"STALE: LOG.CSV checksum mismatch"`
- `frame_crc32`: `0xC4C4A491` (wire LE: `91 A4 C4 C4`)

```gtx-vector
kind=frame
name=del_finding_v2_stale
proto_ver=2
msg_type=0x7F
status=0x05
flags=0x08
req_id=53
payload_len=32
arg0=287454020
arg1=2864434397
crc32=C4C4A491
frame_hex=
47 54 58 01 02 7F 05 08 35 00 00 00 20 00 00 00
44 33 22 11 DD CC BB AA 53 54 41 4C 45 3A 20 4C
4F 47 2E 43 53 56 20 63 68 65 63 6B 73 75 6D 20
6D 69 73 6D 61 74 63 68 91 A4 C4 C4
```

---

## 7. Timeouts, Retries, Quiet Mode & State Diagram

### 7.1 Firmware Timing Constants

| Constant | Value | Firmware Behavior |
| --- | --- | --- |
| `kIdleTimeoutMs` | `15,000 ms` | If no `!GTX` command arrives for 15 s, firmware closes cached file, ends session, resets negotiated version to `1`, shows `"Computer disconnected"` toast, and unmutes diagnostics. **Suspended** while a v2 `DEL_FINDING` confirmation/commit is pending |
| `kDeleteConfirmTimeoutMs` | `30,000 ms` | Local Tab5 touchscreen confirmation window for `DEL_FINDING`; auto-cancels and replies `CANCELED (0x08)` if no local tap on `Delete finding` occurs |
| `kTxStallTimeoutMs` | `3,000 ms` | If USB host stops draining RX for 3 s mid-frame, firmware aborts frame TX without blocking Core 0 or Core 1 |
| `kCopySettleMs` | `800 ms` | Delay after a `FLAG_EOF` `DATA` chunk before transitioning the UI banner from `"Copying findings"` to `"Copy complete"` (prevents flicker between sequential files) |
| `kToastDurationMs` | `3,000 ms` | Duration of `"Copy complete"`, `"Computer disconnected"`, and auto-cleared `"HuntActive"`/`"CheckCard"` banners |
| Command queue depth | `4` | Maximum queued commands between Core 1 RX and Core 0 worker (use half-duplex: 1 in flight) |
| USB TX / RX ringbuffers | `8192 B` / `1024 B` | Holds an entire `4124 B` binary frame without stalling |

### 7.2 Recommended Companion Client Timeouts & Retry Policy

| Operation | Recommended Timeout | Max Retries | Retry Conditions |
| --- | --- | --- | --- |
| Discovery `HELLO` | `1500 ms` | `1` (2 total) | Timeout or CRC mismatch (never retry `UNSUPPORTED_VER`) |
| `STATUS` / `LIST` / `SESSION` / `FILES` / `ROOT` | `3000 ms` | `3` | Timeout or CRC mismatch |
| `READ` chunk | `3000 ms` | `3` | Timeout or CRC mismatch (`READ` is strictly idempotent) |
| `DEL_FINDING` (v2) | **`45000 ms`** | **`0` (NEVER retry!)** | Never auto-retry on timeout, CRC error, `STALE`, `BUSY`, or `CANCELED` |
| `CANCEL` / `BYE` | `1000 ms` | `1` | Best-effort before closing handle |
| Idle keepalive (GUI open, idle) | Every `8000–10000 ms` | — | Send `!GTX <id> STATUS\n` to stay under the `15,000 ms` firmware idle timeout |

**Retry rules:**
- **Increment `req_id` on every retry** (or drain RX before resending) so late responses from an earlier attempt are recognized and discarded cleanly.
- **Do NOT blindly retry** deterministic errors (`BUSY`, `NO_SD`, `NOT_FOUND`, `BAD_REQ`, `BAD_RANGE`, `IO_ERR`, `CANCELED`, `UNSUPPORTED_VER`, `TOO_LARGE`).
- **Handle `STALE` intentionally:** Re-query `FILES`/`ROOT` to obtain the new `(size, mtime, etag)`, truncate the partial local file, and restart from offset `0`.
- **Detect USB disconnect:** On Windows, `ReadFile` / `WriteFile` returning `FALSE` with `ERROR_GEN_FAILURE`, `ERROR_DEVICE_NOT_CONNECTED`, `ERROR_OPERATION_ABORTED`, or `ERROR_BAD_COMMAND` indicates cable removal; close the handle immediately and preserve the partial local file for later `--resume`.

### 7.3 Connection & On-Device UI Banner State Machine

```mermaid
stateDiagram-v2
    [*] --> Hidden
    Hidden --> Connected: HELLO / STATUS (quiet mode ON)
    Connected --> Copying: READ OK ("Copying findings" + progress + Cancel)
    Copying --> Copying: Next READ chunk (progress updated)
    Copying --> Complete: FLAG_EOF + 800 ms idle ("Copy complete")
    Complete --> Copying: Next file READ starts
    Complete --> Connected: 3000 ms toast expires
    Copying --> Connected: Host CANCEL or child taps Cancel (next READ -> CANCELED)
    Connected --> HuntActive: Capture starts or data cmd during hunt (BUSY)
    Copying --> HuntActive: Capture starts mid-copy ("Finish the hunt before copying")
    HuntActive --> Connected: Capture stops + 3000 ms
    Connected --> CheckCard: Data cmd with no SD (NO_SD) or SD IO_ERR
    Copying --> CheckCard: SD removed / IO_ERR ("Check the memory card")
    CheckCard --> Connected: SD mounted + 3000 ms
    Connected --> Disconnected: BYE, USB unplug, or 15 s idle timeout (quiet mode OFF)
    Copying --> Disconnected: BYE, USB unplug, or 15 s idle timeout (quiet mode OFF)
    Complete --> Disconnected: BYE, USB unplug, or 15 s idle timeout (quiet mode OFF)
    Disconnected --> Hidden: 3000 ms toast expires
```

---

## 8. Complete Worked Examples

### 8.1 Example 1 — Discovery, Status & Paginated Browse Session

```text
Host -> Tab5: !GTX 1 HELLO 1\n
Tab5 -> Host: [FRAME type=HELLO(0x01) status=OK flags=0x08 req_id=1 arg0=1 arg1=4096]
              proto=1\n
              fw=1.1.0\n
              device=GhostTrap-Tab5\n
              id=TAB5-AABBCCDDEEFF\n
              max_chunk=4096\n
              caps=READONLY,RESUME,PAGINATE,CRC32,DELETE_V2\n

Host -> Tab5: !GTX 2 STATUS\n
Tab5 -> Host: [FRAME type=STATUS(0x02) status=OK flags=0x08 req_id=2 arg0=1 arg1=2]
              capture=0\nsd=1\nbatt_pct=86\nbatt_mv=8140\nsessions=2\nepoch=1\ntransfer=idle\nuptime_s=125\n

Host -> Tab5: !GTX 3 LIST 0\n
Tab5 -> Host: [FRAME type=LIST(0x03) status=OK flags=0x08 req_id=3 arg0=1 arg1=0]
              00000007\tGT4\t2026-12-12 23:55:00\t60\t3\t1\tcomplete\t1\t482910\n
              00000006\tGT4\t2026-12-12 22:10:00\t120\t0\t0\tinterrupted\t0\t9142\n

Host -> Tab5: !GTX 4 SESSION 00000007\n
Tab5 -> Host: [FRAME type=SESSION(0x04) status=OK flags=0x08 req_id=4 arg0=1 arg1=5]
              id=00000007\nlog_ver=GT4\nstart=2026-12-12 23:55:00\nduration_s=60\n
              findings=3\nstarred=1\nstatus=complete\nhas_log=1\nhas_bak=1\n
              has_stars=1\nhas_stars_bak=0\nfile_count=5\ntotal_bytes=482910\nepoch=1\n

Host -> Tab5: !GTX 5 FILES 00000007 0\n
Tab5 -> Host: [FRAME type=FILES(0x05) status=OK flags=0x0A(SD|MORE_CHUNKS) req_id=5 arg0=1 arg1=4]
              S/00000007/LOG.CSV\tGT/00000007/LOG.CSV\t1234\t1765583700\tAB4BF107\tlog\n
              S/00000007/LOG.BAK\tGT/00000007/LOG.BAK\t1234\t1765583700\t11223344\tlog_bak\n
              ... (page 1 fills <= 4096 B; arg1=4 gives next cursor) ...

Host -> Tab5: !GTX 6 FILES 00000007 4\n
Tab5 -> Host: [FRAME type=FILES(0x05) status=OK flags=0x08 req_id=6 arg0=1 arg1=0]
              S/00000007/M00/00012.WAV\tGT/00000007/M00/00012.WAV\t10000\t1765583712\t55AA1234\taudio\n

Host -> Tab5: !GTX 7 ROOT 0\n
Tab5 -> Host: [FRAME type=ROOT(0x06) status=OK flags=0x08 req_id=7 arg0=1 arg1=0]
              R/EVP_20261212_235500.WAV\tEVP_20261212_235500.WAV\t64044\t1765583700\t99887766\tevp_audio\n

Host -> Tab5: !GTX 8 BYE\n
Tab5 -> Host: [FRAME type=ACK(0x08) status=OK flags=0x08 req_id=8 arg0=0 arg1=0] (0 payload bytes)
```

### 8.2 Example 2 — Multi-Chunk File Download (`10,000`-Byte Audio Clip)

```text
; Target from FILES: file_id=S/00000007/M00/00012.WAV, size=10000, mtime=1765583712, etag=55AA1234

Host -> Tab5: !GTX 10 READ S/00000007/M00/00012.WAV 0 4096 55AA1234\n
Tab5 -> Host: [FRAME type=DATA status=OK flags=0x08 req_id=10 payload_len=4096 arg0=0 arg1=10000]
              <bytes 0..4095>

Host -> Tab5: !GTX 11 READ S/00000007/M00/00012.WAV 4096 4096 55AA1234\n
Tab5 -> Host: [FRAME type=DATA status=OK flags=0x08 req_id=11 payload_len=4096 arg0=4096 arg1=10000]
              <bytes 4096..8191>

Host -> Tab5: !GTX 12 READ S/00000007/M00/00012.WAV 8192 4096 55AA1234\n
Tab5 -> Host: [FRAME type=DATA status=OK flags=0x09(SD|EOF) req_id=12 payload_len=1808 arg0=8192 arg1=10000]
              <bytes 8192..9999>

; Client verifies: total written == 10000 == arg1, FLAG_EOF set, restores file mtime = 1765583712.
```

### 8.3 Example 3 — Interrupted Transfer Resume & `STALE` Recovery

Suppose the USB cable was unplugged after `4096` bytes of `S/00000007/M00/00012.WAV` (ETag `55AA1234`) were written to disk.

**Case A — Same card, file unchanged (clean resume):**
1. Reconnect (`!GTX 1 HELLO 1\n`).
2. Local partial file has `4096` bytes on disk and saved ETag `55AA1234`.
3. Send `!GTX 2 READ S/00000007/M00/00012.WAV 4096 4096 55AA1234\n`.
4. Tab5 verifies `compute_etag(...) == 0x55AA1234`, seeks to `4096`, and returns bytes `4096..8191` (`OK`).
5. Continue until `FLAG_EOF` (`8192..9999`), avoiding re-transferring the first `4096` bytes!

**Case B — SD card was remounted or file changed (`STALE` recovery):**
1. Send `!GTX 2 READ S/00000007/M00/00012.WAV 4096 4096 55AA1234\n`.
2. Tab5 responds:
   ```text
   [FRAME type=ERROR(0x7F) status=STALE(0x05) flags=0x08 req_id=2 arg0=0x55AA1234 arg1=0xAABBCCDD]
   STALE: file modified or remounted
   ```
3. Notice `arg1 != 0`: the file still exists with new ETag `AABBCCDD` (if `arg1 == 0`, the file was removed).
4. Client re-queries `!GTX 3 FILES 00000007 0\n` to refresh `(size, mtime, etag)`, truncates the local partial file to `0` bytes, and restarts cleanly from offset `0` with the new ETag `AABBCCDD`.

### 8.4 Example 4 — Safe Cancellation (On-Device Button or Host `Ctrl-C`)

- **Child taps "Cancel" on the Tab5 banner:**
  ```text
  Host -> Tab5: !GTX 20 READ S/00000007/M00/00012.WAV 4096 4096 55AA1234\n
  Tab5 -> Host: [FRAME type=ERROR(0x7F) status=CANCELED(0x08) flags=0x08 req_id=20 arg0=0 arg1=0]
                CANCELED: canceled on device
  ```
  The companion stops copying immediately, preserves the partial local file for a future resume, and sends `!GTX 21 BYE\n` (or stays idle on the session menu).
- **User presses Cancel / `Ctrl-C` on the PC:**
  ```text
  Host -> Tab5: !GTX 21 CANCEL\n
  Tab5 -> Host: [FRAME type=ACK(0x08) status=OK flags=0x08 req_id=21 arg0=0 arg1=0]
  Host -> Tab5: !GTX 22 BYE\n
  Tab5 -> Host: [FRAME type=ACK(0x08) status=OK flags=0x08 req_id=22 arg0=0 arg1=0]
  ```

### 8.5 Example 5 — Protocol v2 Confirmed Single-Finding Delete (`DEL_FINDING`)

```text
Host -> Tab5: !GTX 1 HELLO 2\n
Tab5 -> Host: [FRAME proto=2 type=HELLO(0x01) status=OK flags=0x08 req_id=1 arg0=2 arg1=4096]
              proto=2\nfw=1.1.0\ndevice=GhostTrap-Tab5\nid=TAB5-AABBCCDDEEFF\n
              max_chunk=4096\ncaps=RESUME,PAGINATE,CRC32,DELETE_V2\n

; Client reads S/00000007/LOG.CSV over READ chunks and computes IEEE 802.3 CRC-32 = AABBCCDD.
Host -> Tab5: !GTX 51 DEL_FINDING 00000007 12 AABBCCDD\n
; Tab5 validates args/CRC/log, previews DeletePreview, opens centered modal on screen:
;   "Hunt #00000007", "Finding at 00:12 (12s)", "3 files", 30 s countdown bar,
;   prominent [Cancel] + separate [Delete finding].
; NO intermediate ACK is sent! Client waits up to 45 s (retries=0).
; User deliberately taps [Delete finding] on the Tab5 touchscreen -> atomic commit -> Review refresh.
Tab5 -> Host: [FRAME proto=2 type=ACK(0x08) status=OK flags=0x08 req_id=51 payload_len=0 arg0=0 arg1=0]

Host -> Tab5: !GTX 52 BYE\n
Tab5 -> Host: [FRAME proto=1 type=ACK(0x08) status=OK flags=0x08 req_id=52 payload_len=0 arg0=0 arg1=0]
```

---

## 9. Firmware & Protocol Compatibility Rules

1. **Major protocol version negotiation:**
   - Default / discovery clients send `!GTX <id> HELLO 1\n` and check `proto_ver == 1`, `proto=1`, and optional `DELETE_V2` in `caps=`.
   - Clients that need single-finding delete send `!GTX <id> HELLO 2\n`, verify `proto_ver == 2` at offset `4`, `proto=2`, and `DELETE_V2` in `caps=`.
   - Unsupported versions return `ERROR / UNSUPPORTED_VER (0x09)` with highest supported version in `arg0` without altering the currently negotiated version.
   - Negotiated version always resets to `1` on `BYE`, USB disconnect, 15 s idle timeout, or a new v1 `HELLO`/`HELLO 1`.
2. **Forward-compatible text parsing:**
   - Ignore unrecognized `key=value` lines in `HELLO`, `STATUS`, and `SESSION`.
   - Ignore unrecognized comma-separated capability flags in `HELLO`'s `caps=` field.
   - Tolerate additional trailing columns in `LIST`, `FILES`, and `ROOT` TSV rows if added in minor revisions (parse columns `0..8` for `LIST` and `0..5` for `FILES`/`ROOT`).
3. **Reserved flags:** Always test individual bits (`flags & 0x01`, `flags & 0x02`, `flags & 0x04`, `flags & 0x08`) and ignore bits `4..7`.
4. **Dynamic chunk ceiling:** Always clamp `READ` `length` to `min(client_chunk_size, hello.max_chunk)` (`4096` in v1/v2) rather than hardcoding a larger size.
5. **Opaque log format versions:** The `log_ver` field in `LIST` and `SESSION` currently yields `GT1`, `GT2`, `GT3`, `GT4`, or `UNKNOWN`. Companion downloaders should treat `log_ver` as an opaque display string and transfer `LOG.CSV` / `LOG.BAK` verbatim.
6. **Strict safety contract:** Protocol v1 guarantees strict read-only access (refusing `DEL_FINDING` with `BAD_REQ`). Protocol v2 permits ONLY confirmed single-finding deletion (`DEL_FINDING`) with mandatory local touchscreen approval, exact `LOG.CSV` CRC-32 validation, zero whole-hunt delete support, and zero auto-retry.
