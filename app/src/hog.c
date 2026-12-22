/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/settings/settings.h>
#include <zephyr/init.h>
#include <zephyr/sys/atomic.h>

#include <zephyr/logging/log.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gatt.h>

#include <zmk/ble.h>
#include <zmk/endpoints_types.h>
#include <zmk/hog.h>
#include <zmk/hid.h>
#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
#include <zmk/pointing/resolution_multipliers.h>
#endif // IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
#if IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)
#include <zmk/hid_indicators.h>
#endif // IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)

enum {
    HIDS_REMOTE_WAKE = BIT(0),
    HIDS_NORMALLY_CONNECTABLE = BIT(1),
};

struct hids_info {
    uint16_t version; /* version number of base USB HID Specification */
    uint8_t code;     /* country HID Device hardware is localized for. */
    uint8_t flags;
} __packed;

struct hids_report {
    uint8_t id;   /* report id */
    uint8_t type; /* report type */
} __packed;

static struct hids_info info = {
    .version = 0x0000,
    .code = 0x00,
    .flags = HIDS_NORMALLY_CONNECTABLE | HIDS_REMOTE_WAKE,
};

enum {
    HIDS_INPUT = 0x01,
    HIDS_OUTPUT = 0x02,
    HIDS_FEATURE = 0x03,
};

static struct hids_report input = {
    .id = ZMK_HID_REPORT_ID_KEYBOARD,
    .type = HIDS_INPUT,
};

#if IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)

static struct hids_report led_indicators = {
    .id = ZMK_HID_REPORT_ID_LEDS,
    .type = HIDS_OUTPUT,
};

#endif // IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)

static struct hids_report consumer_input = {
    .id = ZMK_HID_REPORT_ID_CONSUMER,
    .type = HIDS_INPUT,
};

#if IS_ENABLED(CONFIG_ZMK_POINTING)

static struct hids_report mouse_input = {
    .id = ZMK_HID_REPORT_ID_MOUSE,
    .type = HIDS_INPUT,
};

#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)

static struct hids_report mouse_feature = {
    .id = ZMK_HID_REPORT_ID_MOUSE,
    .type = HIDS_FEATURE,
};

#endif // IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)

#endif // IS_ENABLED(CONFIG_ZMK_POINTING)

static bool host_requests_notification = false;
static uint8_t ctrl_point;
// static uint8_t proto_mode;

#define CHECK_HOST_MODE()                                                                          \
    if (!zmk_endpoint_policy_host_ble_available()) {                                                          \
        return BT_GATT_ERR(BT_ATT_ERR_AUTHORIZATION);                                              \
    }

static ssize_t read_hids_info(struct bt_conn *conn, const struct bt_gatt_attr *attr, void *buf,
                              uint16_t len, uint16_t offset) {
    CHECK_HOST_MODE();
    return bt_gatt_attr_read(conn, attr, buf, len, offset, attr->user_data,
                             sizeof(struct hids_info));
}

static ssize_t read_hids_report_ref(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                    void *buf, uint16_t len, uint16_t offset) {
    CHECK_HOST_MODE();
    return bt_gatt_attr_read(conn, attr, buf, len, offset, attr->user_data,
                             sizeof(struct hids_report));
}

static ssize_t read_hids_report_map(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                    void *buf, uint16_t len, uint16_t offset) {
    CHECK_HOST_MODE();
    return bt_gatt_attr_read(conn, attr, buf, len, offset, zmk_hid_report_desc,
                             sizeof(zmk_hid_report_desc));
}

static ssize_t read_hids_input_report(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                      void *buf, uint16_t len, uint16_t offset) {
    CHECK_HOST_MODE();
    struct zmk_hid_keyboard_report_body *report_body = &zmk_hid_get_keyboard_report()->body;
    return bt_gatt_attr_read(conn, attr, buf, len, offset, report_body,
                             sizeof(struct zmk_hid_keyboard_report_body));
}

#if IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)
static ssize_t write_hids_leds_report(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                      const void *buf, uint16_t len, uint16_t offset,
                                      uint8_t flags) {
    CHECK_HOST_MODE();
    if (offset != 0) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    if (len != sizeof(struct zmk_hid_led_report_body)) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }

    struct zmk_hid_led_report_body *report = (struct zmk_hid_led_report_body *)buf;
    int profile = zmk_ble_profile_index(bt_conn_get_dst(conn));
    if (profile < 0) {
        return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
    }

    struct zmk_endpoint_instance endpoint = {.transport = ZMK_TRANSPORT_BLE,
                                             .ble = {
                                                 .profile_index = profile,
                                             }};
    zmk_hid_indicators_process_report(report, endpoint);

    return len;
}

#endif // IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)

static ssize_t read_hids_consumer_input_report(struct bt_conn *conn,
                                               const struct bt_gatt_attr *attr, void *buf,
                                               uint16_t len, uint16_t offset) {
    CHECK_HOST_MODE();
    struct zmk_hid_consumer_report_body *report_body = &zmk_hid_get_consumer_report()->body;
    return bt_gatt_attr_read(conn, attr, buf, len, offset, report_body,
                             sizeof(struct zmk_hid_consumer_report_body));
}

#if IS_ENABLED(CONFIG_ZMK_POINTING)

static ssize_t read_hids_mouse_input_report(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                            void *buf, uint16_t len, uint16_t offset) {
    CHECK_HOST_MODE();
    struct zmk_hid_mouse_report_body *report_body = &zmk_hid_get_mouse_report()->body;
    return bt_gatt_attr_read(conn, attr, buf, len, offset, report_body,
                             sizeof(struct zmk_hid_mouse_report_body));
}

#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)

static ssize_t read_hids_mouse_feature_report(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                              void *buf, uint16_t len, uint16_t offset) {
    CHECK_HOST_MODE();

    int profile = zmk_ble_profile_index(bt_conn_get_dst(conn));
    if (profile < 0) {
        LOG_DBG("   BT_ATT_ERR_UNLIKELY");
        return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
    }

    struct zmk_endpoint_instance endpoint = {
        .transport = ZMK_TRANSPORT_BLE,
        .ble = {.profile_index = profile},
    };

    struct zmk_pointing_resolution_multipliers mult =
        zmk_pointing_resolution_multipliers_get_profile(endpoint);

    struct zmk_hid_mouse_resolution_feature_report_body report = {
        .wheel_res = mult.wheel,
        .hwheel_res = mult.hor_wheel,
    };

    return bt_gatt_attr_read(conn, attr, buf, len, offset, &report,
                             sizeof(struct zmk_hid_mouse_resolution_feature_report_body));
}

static ssize_t write_hids_mouse_feature_report(struct bt_conn *conn,
                                               const struct bt_gatt_attr *attr, const void *buf,
                                                uint16_t len, uint16_t offset, uint8_t flags) {
    CHECK_HOST_MODE();
    if (offset != 0) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }
    if (len != sizeof(struct zmk_hid_mouse_resolution_feature_report_body)) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
    }

    struct zmk_hid_mouse_resolution_feature_report_body *report =
        (struct zmk_hid_mouse_resolution_feature_report_body *)buf;
    int profile = zmk_ble_profile_index(bt_conn_get_dst(conn));
    if (profile < 0) {
        return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
    }

    struct zmk_endpoint_instance endpoint = {.transport = ZMK_TRANSPORT_BLE,
                                             .ble = {
                                                 .profile_index = profile,
                                             }};
    zmk_pointing_resolution_multipliers_process_report(report, endpoint);

    return len;
}

#endif // IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)

#endif // IS_ENABLED(CONFIG_ZMK_POINTING)

// static ssize_t write_proto_mode(struct bt_conn *conn,
//                                 const struct bt_gatt_attr *attr,
//                                 const void *buf, uint16_t len, uint16_t offset,
//                                 uint8_t flags)
// {
//     printk("PROTO CHANGED\n");
//     return 0;
// }

static void input_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value) {
    host_requests_notification = (value == BT_GATT_CCC_NOTIFY) ? 1 : 0;
    LOG_INF("HOG CCC changed: handle 0x%04x value 0x%04x", bt_gatt_attr_get_handle(attr),
            value);
}

static ssize_t write_ctrl_point(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                const void *buf, uint16_t len, uint16_t offset, uint8_t flags) {
    CHECK_HOST_MODE();
    uint8_t *value = attr->user_data;

    if (offset + len > sizeof(ctrl_point)) {
        return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
    }

    memcpy(value + offset, buf, len);

    return len;
}

/* HID Service Declaration */
BT_GATT_SERVICE_DEFINE(
    hog_svc, BT_GATT_PRIMARY_SERVICE(BT_UUID_HIDS),
    //    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_PROTOCOL_MODE, BT_GATT_CHRC_WRITE_WITHOUT_RESP,
    //                           BT_GATT_PERM_WRITE, NULL, write_proto_mode, &proto_mode),
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_INFO, BT_GATT_CHRC_READ, BT_GATT_PERM_READ, read_hids_info,
                           NULL, &info),
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT_MAP, BT_GATT_CHRC_READ, BT_GATT_PERM_READ_ENCRYPT,
                           read_hids_report_map, NULL, NULL),

    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT, BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                           BT_GATT_PERM_READ_ENCRYPT, read_hids_input_report, NULL, NULL),
    BT_GATT_CCC(input_ccc_changed, BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT),
    BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ_ENCRYPT, read_hids_report_ref,
                       NULL, &input),

    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT, BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                           BT_GATT_PERM_READ_ENCRYPT, read_hids_consumer_input_report, NULL, NULL),
    BT_GATT_CCC(input_ccc_changed, BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT),
    BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ_ENCRYPT, read_hids_report_ref,
                       NULL, &consumer_input),

#if IS_ENABLED(CONFIG_ZMK_POINTING)
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT, BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                           BT_GATT_PERM_READ_ENCRYPT, read_hids_mouse_input_report, NULL, NULL),
    BT_GATT_CCC(input_ccc_changed, BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT),
    BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ_ENCRYPT, read_hids_report_ref,
                       NULL, &mouse_input),

#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT,
                           BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                           BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT,
                           read_hids_mouse_feature_report, write_hids_mouse_feature_report, NULL),
    BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ_ENCRYPT, read_hids_report_ref,
                       NULL, &mouse_feature),
#endif // IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)

#endif // IS_ENABLED(CONFIG_ZMK_POINTING)

#if IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)
    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT,
                           BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                           BT_GATT_PERM_READ_ENCRYPT | BT_GATT_PERM_WRITE_ENCRYPT, NULL,
                           write_hids_leds_report, NULL),
    BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ_ENCRYPT, read_hids_report_ref,
                       NULL, &led_indicators),
#endif // IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)

    BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_CTRL_POINT, BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                            BT_GATT_PERM_WRITE, NULL, write_ctrl_point, &ctrl_point));

bool zmk_hog_keyboard_is_subscribed(struct bt_conn *conn) {
    return conn && bt_gatt_is_subscribed(conn, &hog_svc.attrs[5], BT_GATT_CCC_NOTIFY);
}

K_THREAD_STACK_DEFINE(hog_q_stack, CONFIG_ZMK_BLE_THREAD_STACK_SIZE);

struct k_work_q hog_work_q;

static atomic_t host_session;
static struct k_spinlock host_queue_lock;

struct hog_report {
    struct bt_conn *conn;
    atomic_val_t session;
    int profile;
    union {
        struct zmk_hid_keyboard_report_body keyboard;
        struct zmk_hid_consumer_report_body consumer;
#if IS_ENABLED(CONFIG_ZMK_POINTING)
        struct zmk_hid_mouse_report_body mouse;
#endif
    } body;
};

static int queue_report(struct k_msgq *queue, struct k_work *work, const void *body, size_t len) {
    struct hog_report report = {.session = atomic_get(&host_session),
                                .profile = zmk_ble_active_profile_index()};
    if (!zmk_endpoint_policy_host_ble_available()) {
        return -ENOTCONN;
    }
    report.conn = zmk_ble_active_profile_conn();
    if (!report.conn) {
        return -ENOTCONN;
    }
    memcpy(&report.body, body, len);
    struct hog_report discarded = {0};
    k_spinlock_key_t key = k_spin_lock(&host_queue_lock);
    if (report.session != atomic_get(&host_session) ||
        report.profile != zmk_ble_active_profile_index() || !zmk_endpoint_policy_host_ble_available()) {
        k_spin_unlock(&host_queue_lock, key);
        bt_conn_unref(report.conn);
        return -ENOTCONN;
    }
    int err = k_msgq_put(queue, &report, K_NO_WAIT);
    if (err) {
        k_msgq_get(queue, &discarded, K_NO_WAIT);
        err = k_msgq_put(queue, &report, K_NO_WAIT);
    }
    k_spin_unlock(&host_queue_lock, key);
    if (discarded.conn) {
        bt_conn_unref(discarded.conn);
    }
    if (err) {
        bt_conn_unref(report.conn);
    } else {
        k_work_submit_to_queue(&hog_work_q, work);
    }
    return err;
}

static void send_reports(struct k_msgq *queue, const struct bt_gatt_attr *attr, size_t len) {
    struct hog_report report;
    while (k_msgq_get(queue, &report, K_NO_WAIT) == 0) {
        struct bt_conn_info info;
        if (zmk_endpoint_policy_host_ble_available() && report.session == atomic_get(&host_session) &&
            report.profile == zmk_ble_active_profile_index() &&
            !bt_conn_get_info(report.conn, &info) && info.state == BT_CONN_STATE_CONNECTED &&
            info.role == BT_CONN_ROLE_PERIPHERAL) {
            struct bt_gatt_notify_params params = {
                .attr = attr, .data = &report.body, .len = len};
            /* No lifecycle lock across the stack call: already admitted notifications
             * cannot be recalled, but the held reference can never redirect them. */
            int err = bt_gatt_notify_cb(report.conn, &params);
            if (err) {
                LOG_WRN("HOG notify failed: handle 0x%04x len %u err %d",
                        bt_gatt_attr_get_handle(attr), (unsigned int)len, err);
            }
            if (err == -EPERM && zmk_endpoint_policy_host_ble_available() &&
                report.session == atomic_get(&host_session)) {
                bt_conn_set_security(report.conn, BT_SECURITY_L2);
            }
        }
        bt_conn_unref(report.conn);
    }
}

K_MSGQ_DEFINE(zmk_hog_keyboard_msgq, sizeof(struct hog_report),
              CONFIG_ZMK_BLE_KEYBOARD_REPORT_QUEUE_SIZE, 4);

void send_keyboard_report_callback(struct k_work *work) {
    send_reports(&zmk_hog_keyboard_msgq, &hog_svc.attrs[5],
                 sizeof(struct zmk_hid_keyboard_report_body));
}

K_WORK_DEFINE(hog_keyboard_work, send_keyboard_report_callback);

int zmk_hog_send_keyboard_report(struct zmk_hid_keyboard_report_body *report) {
    return queue_report(&zmk_hog_keyboard_msgq, &hog_keyboard_work, report, sizeof(*report));
};

K_MSGQ_DEFINE(zmk_hog_consumer_msgq, sizeof(struct hog_report),
              CONFIG_ZMK_BLE_CONSUMER_REPORT_QUEUE_SIZE, 4);

void send_consumer_report_callback(struct k_work *work) {
    send_reports(&zmk_hog_consumer_msgq, &hog_svc.attrs[9],
                 sizeof(struct zmk_hid_consumer_report_body));
};

K_WORK_DEFINE(hog_consumer_work, send_consumer_report_callback);

int zmk_hog_send_consumer_report(struct zmk_hid_consumer_report_body *report) {
    return queue_report(&zmk_hog_consumer_msgq, &hog_consumer_work, report, sizeof(*report));
};

#if IS_ENABLED(CONFIG_ZMK_POINTING)

K_MSGQ_DEFINE(zmk_hog_mouse_msgq, sizeof(struct hog_report),
              CONFIG_ZMK_BLE_MOUSE_REPORT_QUEUE_SIZE, 4);

void send_mouse_report_callback(struct k_work *work) {
    send_reports(&zmk_hog_mouse_msgq, &hog_svc.attrs[13],
                 sizeof(struct zmk_hid_mouse_report_body));
};

K_WORK_DEFINE(hog_mouse_work, send_mouse_report_callback);

int zmk_hog_send_mouse_report(struct zmk_hid_mouse_report_body *report) {
    return queue_report(&zmk_hog_mouse_msgq, &hog_mouse_work, report, sizeof(*report));
};
#endif // IS_ENABLED(CONFIG_ZMK_POINTING)

void zmk_hog_invalidate_session(void) {
    struct bt_conn *discarded_conns[CONFIG_ZMK_BLE_KEYBOARD_REPORT_QUEUE_SIZE +
                                    CONFIG_ZMK_BLE_CONSUMER_REPORT_QUEUE_SIZE
#if IS_ENABLED(CONFIG_ZMK_POINTING)
                                    + CONFIG_ZMK_BLE_MOUSE_REPORT_QUEUE_SIZE
#endif
    ];
    size_t count = 0;
    struct k_msgq *queues[] = {&zmk_hog_keyboard_msgq, &zmk_hog_consumer_msgq,
#if IS_ENABLED(CONFIG_ZMK_POINTING)
                              &zmk_hog_mouse_msgq,
#endif
    };
    /* Generation publication and draining are indivisible to final enqueue
     * validation. Never release references or enter Bluetooth under this lock. */
    k_spinlock_key_t key = k_spin_lock(&host_queue_lock);
    atomic_inc(&host_session);
    for (size_t i = 0; i < ARRAY_SIZE(queues); i++) {
        struct hog_report discarded;
        for (uint32_t n = 0; n < queues[i]->max_msgs; n++) {
            if (k_msgq_get(queues[i], &discarded, K_NO_WAIT)) {
                break;
            }
            discarded_conns[count++] = discarded.conn;
        }
    }
    k_spin_unlock(&host_queue_lock, key);
    for (size_t i = 0; i < count; i++) {
        bt_conn_unref(discarded_conns[i]);
    }
}

int zmk_hog_send_exit_release(struct bt_conn *conn) {
    /* Pinned Zephyr att.c uses K_NO_WAIT for notifications on sysworkq only.
     * Refuse other contexts instead of risking a wait during mode teardown. */
    if (k_current_get() != k_work_queue_thread_get(&k_sys_work_q)) {
        return -EWOULDBLOCK;
    }
    struct bt_conn_info info;
    if (!conn || !zmk_endpoint_policy_host_ble_available() || bt_conn_get_info(conn, &info) ||
        info.role != BT_CONN_ROLE_PERIPHERAL || info.state != BT_CONN_STATE_CONNECTED) {
        return -ENOTCONN;
    }
    /* Remove pending presses before the direct release attempt. An already
     * in-flight notify cannot be recalled or ordered by this queue lock. */
    zmk_hog_invalidate_session();
    struct hog_report zero = {0};
    const size_t sizes[] = {sizeof(zero.body.keyboard), sizeof(zero.body.consumer),
#if IS_ENABLED(CONFIG_ZMK_POINTING)
                            sizeof(zero.body.mouse),
#endif
    };
    int result = 0;
    for (size_t i = 0; i < ARRAY_SIZE(sizes); i++) {
        struct bt_gatt_notify_params params = {
            .attr = &hog_svc.attrs[5 + 4 * i], .data = &zero.body, .len = sizes[i]};
        int err = bt_gatt_notify_cb(conn, &params);
        if (err && !result) {
            result = err;
        }
    }
    zmk_hog_invalidate_session();
    return result;
}

static int zmk_hog_init(void) {
    static const struct k_work_queue_config queue_config = {.name = "HID Over GATT Send Work"};
    k_work_queue_start(&hog_work_q, hog_q_stack, K_THREAD_STACK_SIZEOF(hog_q_stack),
                       CONFIG_ZMK_BLE_THREAD_PRIORITY, &queue_config);

    return 0;
}

SYS_INIT(zmk_hog_init, APPLICATION, CONFIG_ZMK_BLE_INIT_PRIORITY);
