/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>

#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_hid.h>
#include <string.h>

#include <zmk/usb.h>
#include <zmk/hid.h>
#include <zmk/keymap.h>

#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
#include <zmk/pointing/resolution_multipliers.h>
#endif // IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)

#if IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)
#include <zmk/hid_indicators.h>
#endif // IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)

#include <zmk/event_manager.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

static const struct device *hid_dev;

enum hid_report_kind { HID_KEYBOARD, HID_CONSUMER, HID_MOUSE };

#if IS_ENABLED(CONFIG_ZMK_USB_HID_ASYNC_QUEUE)
#define ZMK_USB_HID_QUEUE_DEPTH 32
#define ZMK_USB_HID_MAX_REPORT_SIZE 64
#define USB_HID_IN_TIMEOUT_MS 30
#define USB_HID_RETRY_MS 5

struct zmk_usb_hid_item {
    uint32_t revision;
    enum hid_report_kind kind;
    uint8_t len;
    uint8_t data[ZMK_USB_HID_MAX_REPORT_SIZE];
};

K_MSGQ_DEFINE(zmk_usb_hid_msgq, sizeof(struct zmk_usb_hid_item), ZMK_USB_HID_QUEUE_DEPTH, 4);
K_THREAD_STACK_DEFINE(zmk_usb_hid_stack, 1024);
static struct k_thread zmk_usb_hid_thread;
static K_SEM_DEFINE(hid_wake, 0, 1);
static struct k_spinlock hid_lock;
static struct zmk_usb_hid_item latest_reports[HID_MOUSE];
static unsigned int dirty_reports;
static uint32_t report_revision;
static uint32_t usb_session;
static bool configured;
static bool suspended;
static bool wake_requested;
static bool in_pending;

static void mark_report_dirty(enum hid_report_kind kind) {
    if (kind < HID_MOUSE && latest_reports[kind].len != 0) {
        dirty_reports |= BIT(kind);
    }
}

void zmk_usb_hid_status_changed(enum usb_dc_status_code status) {
    k_spinlock_key_t key = k_spin_lock(&hid_lock);
    switch (status) {
    case USB_DC_ERROR:
    case USB_DC_RESET:
    case USB_DC_DISCONNECTED:
    case USB_DC_CONNECTED:
        ++usb_session;
        configured = suspended = wake_requested = in_pending = false;
        k_msgq_purge(&zmk_usb_hid_msgq);
        if (status == USB_DC_DISCONNECTED || status == USB_DC_CONNECTED) {
            memset(latest_reports, 0, sizeof(latest_reports));
        }
        dirty_reports = 0;
        mark_report_dirty(HID_KEYBOARD);
        mark_report_dirty(HID_CONSUMER);
        break;
    case USB_DC_CONFIGURED:
        configured = true;
        break;
    case USB_DC_SUSPEND:
        suspended = true;
        break;
    case USB_DC_RESUME:
        suspended = wake_requested = false;
        break;
    default:
        break;
    }
    k_spin_unlock(&hid_lock, key);
    k_sem_give(&hid_wake);
}

static bool next_dirty_report(struct zmk_usb_hid_item *item) {
    for (enum hid_report_kind kind = HID_KEYBOARD; kind < HID_MOUSE; kind++) {
        if (dirty_reports & BIT(kind)) {
            *item = latest_reports[kind];
            return true;
        }
    }
    return false;
}

static void zmk_usb_hid_tx_loop(void *a, void *b, void *c) {
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);

    struct zmk_usb_hid_item item;
    int64_t deadline = 0;
    uint32_t session = 0;
    bool repair_submitted = false;
    while (true) {
        k_spinlock_key_t key = k_spin_lock(&hid_lock);
        if (repair_submitted && !in_pending) {
            if (session == usb_session && item.revision == latest_reports[item.kind].revision) {
                dirty_reports &= ~BIT(item.kind);
            }
            repair_submitted = false;
        }
        bool wake_host = configured && suspended && !wake_requested &&
                         (dirty_reports || k_msgq_num_used_get(&zmk_usb_hid_msgq));
        wake_requested |= wake_host;
        int64_t now = k_uptime_get();
        if (in_pending && now >= deadline) {
            mark_report_dirty(item.kind);
            repair_submitted = false;
            /* The private DWC2 patch rejects writes while the endpoint still
             * owns the previous report or its completion IRQ is pending. */
            if (IS_ENABLED(CONFIG_LAB_ESP32S3_USB_PATCH) && !suspended) {
                in_pending = false;
            } else {
                deadline = now + USB_HID_IN_TIMEOUT_MS;
            }
        }
        bool can_send = configured && !suspended && !in_pending;
        bool send = can_send && k_msgq_get(&zmk_usb_hid_msgq, &item, K_NO_WAIT) == 0;
        bool repair = can_send && !send && next_dirty_report(&item);
        send |= repair;
        if (!send) {
            k_timeout_t wait = in_pending ? K_MSEC(deadline - now) : K_FOREVER;
            k_spin_unlock(&hid_lock, key);
            if (wake_host) {
                usb_wakeup_request();
            }
            k_sem_take(&hid_wake, wait);
            continue;
        }

        in_pending = true;
        deadline = now + USB_HID_IN_TIMEOUT_MS;
        session = usb_session;
        uint32_t written = 0;
        int err;
        if (IS_ENABLED(CONFIG_LAB_ESP32S3_USB_PATCH)) {
            /* Patched interrupt-IN submission is nonblocking. Keep the
             * USB IRQ from acknowledging an older transfer in this gap. */
            err = hid_int_ep_write(hid_dev, item.data, item.len, &written);
            k_spin_unlock(&hid_lock, key);
        } else {
            k_spin_unlock(&hid_lock, key);
            err = hid_int_ep_write(hid_dev, item.data, item.len, &written);
        }
        repair_submitted = repair && !err && written == item.len;
        if (err || written != item.len) {
            key = k_spin_lock(&hid_lock);
            if (session == usb_session) {
                /* A partial write can still own the endpoint until its callback. */
                if (err || written == 0) {
                    in_pending = false;
                }
                mark_report_dirty(item.kind);
            }
            k_spin_unlock(&hid_lock, key);
            k_msleep(USB_HID_RETRY_MS);
        }
    }
}

static void in_ready_cb(const struct device *dev) {
    ARG_UNUSED(dev);
    k_spinlock_key_t key = k_spin_lock(&hid_lock);
    in_pending = false;
    k_spin_unlock(&hid_lock, key);
    k_sem_give(&hid_wake);
}
#else
static K_SEM_DEFINE(hid_sem, 1, 1);
static void in_ready_cb(const struct device *dev) { k_sem_give(&hid_sem); }
#endif

#define HID_GET_REPORT_TYPE_MASK 0xff00
#define HID_GET_REPORT_ID_MASK 0x00ff

#define HID_REPORT_TYPE_INPUT 0x100
#define HID_REPORT_TYPE_OUTPUT 0x200
#define HID_REPORT_TYPE_FEATURE 0x300

#if IS_ENABLED(CONFIG_ZMK_USB_BOOT)
static uint8_t hid_protocol = HID_PROTOCOL_REPORT;

static void set_proto_cb(const struct device *dev, uint8_t protocol) {
    if (hid_protocol == protocol) {
        return;
    }
#if IS_ENABLED(CONFIG_ZMK_USB_HID_ASYNC_QUEUE)
    k_spinlock_key_t key = k_spin_lock(&hid_lock);
    k_msgq_purge(&zmk_usb_hid_msgq);
    memset(latest_reports, 0, sizeof(latest_reports));
    dirty_reports = 0;
    hid_protocol = protocol;
    k_spin_unlock(&hid_lock, key);
#else
    hid_protocol = protocol;
#endif
}

void zmk_usb_hid_set_protocol(uint8_t protocol) { set_proto_cb(hid_dev, protocol); }
#endif /* IS_ENABLED(CONFIG_ZMK_USB_BOOT) */

static uint8_t *get_keyboard_report(size_t *len) {
#if IS_ENABLED(CONFIG_ZMK_USB_BOOT)
    if (hid_protocol != HID_PROTOCOL_REPORT) {
        zmk_hid_boot_report_t *boot_report = zmk_hid_get_boot_report();
        *len = sizeof(*boot_report);
        return (uint8_t *)boot_report;
    }
#endif
    struct zmk_hid_keyboard_report *report = zmk_hid_get_keyboard_report();
    *len = sizeof(*report);
    return (uint8_t *)report;
}

static int get_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    switch (setup->wValue & HID_GET_REPORT_TYPE_MASK) {
    case HID_REPORT_TYPE_FEATURE:
        switch (setup->wValue & HID_GET_REPORT_ID_MASK) {
#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
        case ZMK_HID_REPORT_ID_MOUSE:
            static struct zmk_hid_mouse_resolution_feature_report res_feature_report;

            struct zmk_endpoint_instance endpoint = {
                .transport = ZMK_TRANSPORT_USB,
            };

            *len = sizeof(struct zmk_hid_mouse_resolution_feature_report);
            struct zmk_pointing_resolution_multipliers mult =
                zmk_pointing_resolution_multipliers_get_profile(endpoint);

            res_feature_report.body.wheel_res = mult.wheel;
            res_feature_report.body.hwheel_res = mult.hor_wheel;
            *data = (uint8_t *)&res_feature_report;
            break;
#endif // IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
        default:
            return -ENOTSUP;
        }
        break;
    case HID_REPORT_TYPE_INPUT:
        switch (setup->wValue & HID_GET_REPORT_ID_MASK) {
        case ZMK_HID_REPORT_ID_KEYBOARD: {
            size_t size;
            *data = get_keyboard_report(&size);
            *len = (int32_t)size;
            break;
        }
        case ZMK_HID_REPORT_ID_CONSUMER: {
            struct zmk_hid_consumer_report *report = zmk_hid_get_consumer_report();
            *data = (uint8_t *)report;
            *len = sizeof(*report);
            break;
        }
        default:
            LOG_ERR("Invalid report ID %d requested", setup->wValue & HID_GET_REPORT_ID_MASK);
            return -EINVAL;
        }
        break;
    default:
        /*
         * 7.2.1 of the HID v1.11 spec is unclear about handling requests for reports that do not
         * exist For requested reports that aren't input reports, return -ENOTSUP like the Zephyr
         * subsys does
         */
        LOG_ERR("Unsupported report type %d requested", (setup->wValue & HID_GET_REPORT_TYPE_MASK)
                                                            << 8);
        return -ENOTSUP;
    }

    return 0;
}

static int set_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    switch (setup->wValue & HID_GET_REPORT_TYPE_MASK) {
    case HID_REPORT_TYPE_FEATURE:
        switch (setup->wValue & HID_GET_REPORT_ID_MASK) {
#if IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
        case ZMK_HID_REPORT_ID_MOUSE:
            if (*len != sizeof(struct zmk_hid_mouse_resolution_feature_report)) {
                return -EINVAL;
            }

            struct zmk_hid_mouse_resolution_feature_report *report =
                (struct zmk_hid_mouse_resolution_feature_report *)*data;
            struct zmk_endpoint_instance endpoint = {
                .transport = ZMK_TRANSPORT_USB,
            };

            zmk_pointing_resolution_multipliers_process_report(&report->body, endpoint);

            break;
#endif // IS_ENABLED(CONFIG_ZMK_POINTING_SMOOTH_SCROLLING)
        default:
            return -ENOTSUP;
        }
        break;

    case HID_REPORT_TYPE_OUTPUT:
        switch (setup->wValue & HID_GET_REPORT_ID_MASK) {
#if IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)
        case ZMK_HID_REPORT_ID_LEDS:
            if (*len != sizeof(struct zmk_hid_led_report)) {
                LOG_ERR("LED set report is malformed: length=%d", *len);
                return -EINVAL;
            } else {
                struct zmk_hid_led_report *report = (struct zmk_hid_led_report *)*data;
                struct zmk_endpoint_instance endpoint = {
                    .transport = ZMK_TRANSPORT_USB,
                };
                zmk_hid_indicators_process_report(&report->body, endpoint);
            }
            break;
#endif // IS_ENABLED(CONFIG_ZMK_HID_INDICATORS)
        default:
            LOG_ERR("Invalid report ID %d requested", setup->wValue & HID_GET_REPORT_ID_MASK);
            return -EINVAL;
        }
        break;
    default:
        LOG_ERR("Unsupported report type %d requested",
                (setup->wValue & HID_GET_REPORT_TYPE_MASK) >> 8);
        return -ENOTSUP;
    }

    return 0;
}

static const struct hid_ops ops = {
#if IS_ENABLED(CONFIG_ZMK_USB_BOOT)
    .protocol_change = set_proto_cb,
#endif
    .int_in_ready = in_ready_cb,
    .get_report = get_report_cb,
    .set_report = set_report_cb,
};

static int zmk_usb_hid_send_report(enum hid_report_kind kind, const uint8_t *report, size_t len) {
#if IS_ENABLED(CONFIG_ZMK_USB_HID_ASYNC_QUEUE)
    if (len > ZMK_USB_HID_MAX_REPORT_SIZE) {
        return -EMSGSIZE;
    }
    struct zmk_usb_hid_item item = {.kind = kind, .len = (uint8_t)len};
    memcpy(item.data, report, len);
    k_spinlock_key_t key = k_spin_lock(&hid_lock);
    int err = -ENODEV;
    if (kind < HID_MOUSE) {
        item.revision = ++report_revision;
        latest_reports[kind] = item;
    }
    if (configured) {
        /* Once overloaded, drain older frames before replaying the latest
         * state. Do not enqueue newer edges ahead of that repair. */
        err = dirty_reports ? -ENOMSG : k_msgq_put(&zmk_usb_hid_msgq, &item, K_NO_WAIT);
    }
    if (err) {
        mark_report_dirty(kind);
    }
    k_spin_unlock(&hid_lock, key);
    k_sem_give(&hid_wake);
    return err;
#else
    ARG_UNUSED(kind);
    switch (zmk_usb_get_status()) {
    case USB_DC_SUSPEND:
        return usb_wakeup_request();
    case USB_DC_ERROR:
    case USB_DC_RESET:
    case USB_DC_DISCONNECTED:
    case USB_DC_UNKNOWN:
        return -ENODEV;
    default:
        k_sem_take(&hid_sem, K_MSEC(30));
        int err = hid_int_ep_write(hid_dev, report, len, NULL);

        if (err) {
            k_sem_give(&hid_sem);
        }

        return err;
    }
#endif
}

int zmk_usb_hid_send_keyboard_report(void) {
    size_t len;
    uint8_t *report = get_keyboard_report(&len);
    return zmk_usb_hid_send_report(HID_KEYBOARD, report, len);
}

int zmk_usb_hid_send_consumer_report(void) {
#if IS_ENABLED(CONFIG_ZMK_USB_BOOT)
    if (hid_protocol == HID_PROTOCOL_BOOT) {
        return -ENOTSUP;
    }
#endif /* IS_ENABLED(CONFIG_ZMK_USB_BOOT) */

    struct zmk_hid_consumer_report *report = zmk_hid_get_consumer_report();
    return zmk_usb_hid_send_report(HID_CONSUMER, (uint8_t *)report, sizeof(*report));
}

#if IS_ENABLED(CONFIG_ZMK_POINTING)
int zmk_usb_hid_send_mouse_report() {
#if IS_ENABLED(CONFIG_ZMK_USB_BOOT)
    if (hid_protocol == HID_PROTOCOL_BOOT) {
        return -ENOTSUP;
    }
#endif /* IS_ENABLED(CONFIG_ZMK_USB_BOOT) */

    struct zmk_hid_mouse_report *report = zmk_hid_get_mouse_report();
    return zmk_usb_hid_send_report(HID_MOUSE, (uint8_t *)report, sizeof(*report));
}
#endif // IS_ENABLED(CONFIG_ZMK_POINTING)

static int zmk_usb_hid_init(void) {
    hid_dev = device_get_binding("HID_0");
    if (hid_dev == NULL) {
        LOG_ERR("Unable to locate HID device");
        return -EINVAL;
    }

    usb_hid_register_device(hid_dev, zmk_hid_report_desc, sizeof(zmk_hid_report_desc), &ops);

#if IS_ENABLED(CONFIG_ZMK_USB_BOOT)
    usb_hid_set_proto_code(hid_dev, HID_BOOT_IFACE_CODE_KEYBOARD);
#endif /* IS_ENABLED(CONFIG_ZMK_USB_BOOT) */

    usb_hid_init(hid_dev);

#if IS_ENABLED(CONFIG_ZMK_USB_HID_ASYNC_QUEUE)
    k_thread_create(&zmk_usb_hid_thread, zmk_usb_hid_stack,
                    K_THREAD_STACK_SIZEOF(zmk_usb_hid_stack), zmk_usb_hid_tx_loop, NULL, NULL,
                    NULL, K_PRIO_PREEMPT(0), 0, K_NO_WAIT);
#endif

    return 0;
}

SYS_INIT(zmk_usb_hid_init, APPLICATION, CONFIG_ZMK_USB_HID_INIT_PRIORITY);
