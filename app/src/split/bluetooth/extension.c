/* SPDX-License-Identifier: MIT */
#include <zmk/split/bluetooth/extension.h>
__weak bool zmk_split_bt_extension_keep_central_link(void) { return false; }
__weak bool zmk_split_bt_extension_keep_peripheral_link(void) { return false; }
__weak bool zmk_split_bt_extension_requires_security(void) { return false; }
__weak bool zmk_split_bt_extension_open_advertising(void) { return false; }
__weak void zmk_split_bt_extension_central_ready(struct bt_conn *conn, uint32_t generation) {
    ARG_UNUSED(conn); ARG_UNUSED(generation);
}
__weak void zmk_split_bt_extension_central_disconnected(struct bt_conn *conn) { ARG_UNUSED(conn); }
