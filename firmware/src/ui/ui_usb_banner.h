/**
 * @file ui_usb_banner.h
 * @brief Child-friendly bare-metal USB connection & transfer progress banner (`ui_gfx.*` only).
 */

#pragma once

#include "ui_common.h"
#include "gtx_protocol.h"

struct UiUsbBannerSnapshot {
    gtx::BannerState         state                = gtx::BannerState::Hidden;
    uint32_t                 file_offset          = 0;
    uint32_t                 file_size            = 0;
    uint64_t                 session_bytes_copied = 0;
    uint32_t                 files_completed      = 0;
    bool                     can_cancel           = false;
    gtx::DeleteModalSnapshot delete_modal{};
};

/* Thread-safe state publisher (called from Core-0 USB transfer worker or host tests). */
void ui_usb_banner_set_state(const UiUsbBannerSnapshot& snap);
UiUsbBannerSnapshot ui_usb_banner_get_state(void);

/* Register callback invoked when the child taps the Cancel button while copying. */
void ui_usb_banner_set_cancel_callback(void (*cb)(void));

/* Register callbacks invoked when the user taps Delete finding or Cancel on the v2 delete modal.
 * Both receive the modal's `seq` so the engine can discard taps aimed at an earlier request. */
void ui_usb_banner_set_delete_callbacks(void (*on_confirm)(uint32_t modal_seq),
                                        void (*on_cancel)(uint32_t modal_seq));

/* Geometry helpers (Landscape 1280x720 & Portrait 720x1280; never overlaps UI_TOPBAR_H). */
UiRect ui_usb_banner_rect(bool on_main_screen);
UiRect ui_usb_banner_cancel_rect(const UiRect& banner_rect);

/* Centered local delete confirmation modal geometry & state helpers. */
bool   ui_usb_banner_modal_active(void);
UiRect ui_usb_delete_modal_rect(void);
UiRect ui_usb_delete_cancel_rect(const UiRect& modal_rect);
UiRect ui_usb_delete_confirm_rect(const UiRect& modal_rect);

/* Touch & draw integration for ui_manager.cpp (returns true if touch was consumed/blocked).
 * While the delete modal is active every touch is blocked. "Delete finding" only fires on a
 * fresh single-finger press AFTER that exact modal (seq) has been drawn AND all fingers have
 * left the screen since; Cancel is always available. */
bool ui_usb_banner_touch(const tab5_touch_state_t* touch, bool on_main_screen);
void ui_usb_banner_draw(bool full_redraw, bool on_main_screen);

/* Test/diagnostic helpers: modal seq last drawn and last armed for a fresh confirming tap. */
uint32_t ui_usb_banner_modal_drawn_seq(void);
uint32_t ui_usb_banner_modal_armed_seq(void);

/* Exact kid-friendly title text for a banner state (null when Hidden). */
const char* ui_usb_banner_title(gtx::BannerState state);
