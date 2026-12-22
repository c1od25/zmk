/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/conn.h>

/* Nonblocking policy hooks. Default behavior matches the standard split. */
bool zmk_split_bt_transport_available(void);
bool zmk_split_bt_extension_keep_central_link(void);
bool zmk_split_bt_extension_keep_peripheral_link(void);
bool zmk_split_bt_extension_requires_security(void);
bool zmk_split_bt_extension_open_advertising(void);
/* Bluetooth RX context; conn is borrowed. Extensions retain it if needed.
 * ready means required ordinary split handles were found; CCC writes may
 * still be pending. It does not establish extension readiness.
 * disconnected runs after ATT teardown and outside the split event mutex. */
void zmk_split_bt_extension_central_ready(struct bt_conn *conn, uint32_t generation);
void zmk_split_bt_extension_central_disconnected(struct bt_conn *conn);
bool zmk_split_bt_central_link_is_valid(struct bt_conn *conn, uint32_t generation);
/* Queue an extension callback to the system queue. The core revalidates its
 * source, generation and mode before dispatch. No stale task is replayed. */
int zmk_split_bt_central_queue_task(struct bt_conn *conn, uint32_t generation,
                                  void (*callback)(uint8_t), uint8_t value);
/* Caller owns the returned reference. Only the selected incoming split link
 * is returned; a host HID connection is never exposed as a split peer. */
struct bt_conn *zmk_split_bt_peripheral_conn_ref(void);
int zmk_split_bt_queue_service_work(struct k_work *work);
