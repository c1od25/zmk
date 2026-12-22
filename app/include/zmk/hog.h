/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <zmk/keys.h>
#include <zmk/hid.h>

void zmk_hog_invalidate_session(void);
struct bt_conn;
/* Caller holds the connection reference; per-connection keyboard CCC state. */
bool zmk_hog_keyboard_is_subscribed(struct bt_conn *conn);
/* Caller holds conn reference. System workqueue only, before closing host gate.
 * Attempts zero keyboard/consumer/mouse notifications directly, without retries
 * or security escalation. Zero means stack admission, NOT host delivery.
 * Queued reports are invalidated; already in-flight notifications may survive. */
int zmk_hog_send_exit_release(struct bt_conn *conn);

int zmk_hog_send_keyboard_report(struct zmk_hid_keyboard_report_body *body);
int zmk_hog_send_consumer_report(struct zmk_hid_consumer_report_body *body);

#if IS_ENABLED(CONFIG_ZMK_POINTING)
int zmk_hog_send_mouse_report(struct zmk_hid_mouse_report_body *body);
#endif // IS_ENABLED(CONFIG_ZMK_POINTING)
