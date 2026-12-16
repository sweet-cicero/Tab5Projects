/**
 * @file tab5_usb_transfer.h
 * @brief Non-blocking !GTX Protocol v1 USB File Transfer Runtime & Serial TX Quiet-Mode Coordination.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TAB5_FW_VERSION "1.1.0"

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize serial TX & SD I/O coordination mutexes early during setup() before tasks log. */
void tab5_usb_transfer_init_locks(void);

/* Start the Core-0 !GTX USB file transfer worker after capture::init(). */
void tab5_usb_transfer_start(void);

/* Non-blocking handoff of a complete !GTX command line from Core-1 Serial RX to the Core-0 worker. */
bool tab5_usb_transfer_submit_line(const char* line, bool too_long);

/* Immediate event notifications (safe to call from Core 1 UI / capture::start). */
void tab5_usb_transfer_notify_capture_start(void);
void tab5_usb_transfer_request_ui_cancel(void);
/* `modal_seq` is the delete-confirmation request that was on screen when the user tapped;
 * the engine discards taps aimed at an earlier request. */
void tab5_usb_transfer_confirm_delete(uint32_t modal_seq);
void tab5_usb_transfer_cancel_delete(uint32_t modal_seq);

/* Quiet mode + Serial TX serialization so periodic telemetry never corrupts binary !GTX frames. */
bool tab5_usb_diag_muted(void);
void tab5_usb_tx_lock(void);
void tab5_usb_tx_unlock(void);

#ifdef __cplusplus
}
#endif
