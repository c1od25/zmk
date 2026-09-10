"""Host regression: python3 app/tests/split-ble-snapshot/test_snapshot.py.

Compiles production position lifecycle and peripheral enable/advertising functions.
Only their queue, work submission, connection, GATT, and mutex dependencies are substituted.
"""

from pathlib import Path
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parents[2] / "src/split/bluetooth"
    service = (root / "service.c").read_text()
    peripheral = (root / "peripheral.c").read_text()

    def section(source, start, end):
        return source[source.index(start):source.index(end, source.index(start))]

    production = section(service, "static uint8_t position_state[", "static struct zmk_split_run")
    production += section(service, "static ssize_t split_svc_pos_state(", "static ssize_t split_svc_run_behavior(")
    production += section(service, "K_MSGQ_DEFINE(position_state_msgq,", "#if ZMK_KEYMAP_HAS_SENSORS\nK_MSGQ_DEFINE")
    production += section(service, "int zmk_split_transport_peripheral_bt_report_event(", "static ssize_t split_svc_run_behavior(")
    production += section(peripheral, "static bool low_duty_advertising", "static void connected(")
    production += section(peripheral, "static void find_first_conn(", "static void notify_transport_status(void);")

    harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/types.h>
#define POS_STATE_LEN 16
#define CONFIG_ZMK_SPLIT_BLE_PERIPHERAL_POSITION_QUEUE_SIZE 2
#define IS_ENABLED(x) 0
#define K_NO_WAIT 0
#define K_FOREVER -1
#define LOG_DBG(...) ((void)0)
#define LOG_WRN(...) ((void)0)
#define LOG_ERR(...) ((void)0)
#define WRITE_BIT(x, bit, value) ((x) = ((x) & ~(1u << (bit))) | ((value) << (bit)))
#define K_MUTEX_DEFINE(name) pthread_mutex_t name = PTHREAD_MUTEX_INITIALIZER
static sem_t notify_entered, notify_release;
static void k_mutex_lock(pthread_mutex_t *mutex, int timeout) {
    assert(timeout == K_FOREVER);
    assert(pthread_mutex_lock(mutex) == 0);
}
#define k_mutex_unlock(m) assert(pthread_mutex_unlock(m) == 0)
struct msgq { uint8_t data[2][POS_STATE_LEN]; int count; };
#define K_MSGQ_DEFINE(name, ...) struct msgq name
static int k_msgq_put(struct msgq *q, const void *data, int timeout) {
    assert(timeout == K_NO_WAIT);
    if (q->count == 2) { return -ENOMSG; }
    memcpy(q->data[q->count++], data, POS_STATE_LEN);
    return 0;
}
static int k_msgq_get(struct msgq *q, void *data, int timeout) {
    assert(timeout == K_NO_WAIT);
    if (!q->count) { return -ENOMSG; }
    memcpy(data, q->data[0], POS_STATE_LEN);
    memmove(q->data[0], q->data[1], (--q->count) * POS_STATE_LEN);
    return 0;
}
static int purges;
static void k_msgq_purge(struct msgq *q) { q->count = 0; purges++; }
struct k_work { int unused; };
#define K_WORK_DEFINE(name, cb) struct k_work name
static int service_work_q, submissions;
static int k_work_submit(struct k_work *work) { (void)work; submissions++; return 0; }
static int k_work_submit_to_queue(int *queue, struct k_work *work) {
    (void)queue; return k_work_submit(work);
}
#define BT_CONN_STATE_CONNECTED 1
#define BT_CONN_ROLE_PERIPHERAL 1
struct bt_conn_info { int state, role; };
struct bt_conn { struct bt_conn_info info; int refs, info_error, sent; uint8_t last; };
static int bt_conn_get_info(struct bt_conn *conn, struct bt_conn_info *info) {
    *info = conn->info; return conn->info_error;
}
static struct bt_conn *bt_conn_ref(struct bt_conn *conn) { conn->refs++; return conn; }
static void bt_conn_unref(struct bt_conn *conn) { assert(conn->refs > 0); conn->refs--; }
struct bt_gatt_attr { int unused; };
static struct { struct bt_gatt_attr attrs[2]; } split_svc;
static ssize_t bt_gatt_attr_read(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                                void *buf, uint16_t len, uint16_t offset,
                                const void *data, uint16_t size) {
    (void)conn; (void)attr;
    assert(offset <= size);
    if (len > size - offset) { len = size - offset; }
    memcpy(buf, (const uint8_t *)data + offset, len);
    return len;
}
static int bt_gatt_notify(struct bt_conn *, const struct bt_gatt_attr *, const void *, uint16_t);
#define ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_KEY_POSITION_EVENT 1
struct zmk_split_transport_peripheral_event {
    int type;
    struct { struct { uint8_t position; bool pressed; } key_position_event; } data;
};
static bool mode_available = true;
static int advertisements, stops, disconnects;
static bool lab_mode_ble_transport_available(void) { return mode_available; }
static int start_advertising(bool low_duty) { (void)low_duty; advertisements++; return 0; }
#define BT_CONN_TYPE_LE 1
#define BT_HCI_ERR_REMOTE_USER_TERM_CONN 0x13
static struct bt_conn connection = {.info = {BT_CONN_STATE_CONNECTED, BT_CONN_ROLE_PERIPHERAL}};
static struct bt_conn replacement = {.info = {BT_CONN_STATE_CONNECTED, BT_CONN_ROLE_PERIPHERAL}};
static struct bt_conn central = {.info = {BT_CONN_STATE_CONNECTED, 0}};
static struct bt_conn disconnected = {.info = {0, BT_CONN_ROLE_PERIPHERAL}};
static struct bt_conn invalid = {.info_error = -EINVAL};
static struct bt_conn *current = &connection;
static void bt_conn_foreach(int type, void (*cb)(struct bt_conn *, void *), void *data) {
    assert(type == BT_CONN_TYPE_LE);
    cb(&invalid, data); cb(&central, data); cb(&disconnected, data);
    if (current) { cb(current, data); }
}
static int bt_conn_disconnect(struct bt_conn *conn, int reason) {
    (void)conn; (void)reason; disconnects++; return 0;
}
static int bt_le_adv_stop(void) { stops++; return 0; }
""" + production + r"""
static int notifications;
static uint8_t last[POS_STATE_LEN];
static bool pause_notify;
static int notify_error;
static int bt_gatt_notify(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                          const void *data, uint16_t len) {
    (void)attr;
    assert(len == POS_STATE_LEN);
    assert(conn && conn->refs == 1);
    assert(conn != &central && conn != &disconnected && conn != &invalid);
    assert(pthread_mutex_trylock(&position_state_mutex) == 0);
    assert(pthread_mutex_unlock(&position_state_mutex) == 0);
    if (pause_notify) {
        sem_post(&notify_entered);
        assert(sem_wait(&notify_release) == 0);
        pause_notify = false;
    }
    memcpy(last, data, len);
    notifications++;
    conn->sent++;
    conn->last = last[0];
    return notify_error;
}
static int key(uint8_t position, bool pressed) {
    struct zmk_split_transport_peripheral_event ev = {
        .type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_KEY_POSITION_EVENT,
        .data.key_position_event = {.position = position, .pressed = pressed}};
    return zmk_split_transport_peripheral_bt_report_event(&ev);
}
static void check_read(uint8_t expected) {
    uint8_t state[POS_STATE_LEN];
    assert(split_svc_pos_state(NULL, NULL, state, sizeof(state), 0) == POS_STATE_LEN);
    assert(state[0] == expected);
    for (int i = 1; i < POS_STATE_LEN; i++) { assert(state[i] == 0); }
}
static void *worker(void *unused) {
    (void)unused; send_position_state_callback(NULL); return NULL;
}
int main(void) {
    assert(sem_init(&notify_entered, 0, 0) == 0);
    assert(sem_init(&notify_release, 0, 0) == 0);
    assert(key(0, true) == -ENODEV);
    assert(split_peripheral_bt_set_enabled(false) == 0 && purges == 0);
    assert(split_peripheral_bt_set_enabled(true) == 0 && purges == 1);
    assert(key(0, true) == 0);
    assert(split_peripheral_bt_set_enabled(true) == 0);
    assert(purges == 1 && position_state_msgq.count == 1 && submissions == 2);
    zmk_split_bt_service_set_enabled(true);
    assert(purges == 1 && position_state_msgq.count == 1);
    check_read(1);
    assert(key(127, true) == 0);
    assert(split_peripheral_bt_set_enabled(false) == 0);
    assert(position_state_msgq.count == 0);
    check_read(0);
    assert(key(1, true) == -ENODEV);
    send_position_state_callback(NULL);
    advertising_cb(NULL);
    assert(notifications == 0 && advertisements == 0);
    assert(split_peripheral_bt_set_enabled(false) == 0);
    assert(purges == 2 && stops == 1 && disconnects == 1);
    assert(split_peripheral_bt_set_enabled(true) == 0);
    send_position_state_callback(NULL); /* Old pending work after re-enable. */
    assert(notifications == 0);
    mode_available = false;
    advertising_cb(NULL);
    assert(advertisements == 0);
    mode_available = true;
    advertising_cb(NULL);
    assert(advertisements == 1);
    assert(key(1, true) == 0); /* New key must not resurrect held key 0. */
    send_position_state_callback(NULL);
    assert(notifications == 1 && last[0] == 2);
    assert(key(0, false) == 0);
    assert(key(0, true) == 0);
    assert(key(0, false) == 0); /* Full queue drops oldest, retains latest. */
    assert(position_state_msgq.count == 2);
    send_position_state_callback(NULL);
    assert(notifications == 3 && last[0] == 2);
    assert(key(0, true) == 0);
    pause_notify = true;
    pthread_t sender;
    assert(pthread_create(&sender, NULL, worker, NULL) == 0);
    assert(sem_wait(&notify_entered) == 0);
    /* Reads, producers and lifecycle transitions finish while notify is paused. */
    check_read(3);
    assert(key(3, true) == 0);
    check_read(11);
    assert(connection.refs == 1);
    assert(split_peripheral_bt_set_enabled(false) == 0);
    current = &replacement;
    assert(split_peripheral_bt_set_enabled(true) == 0);
    check_read(0);
    assert(position_state_msgq.count == 0);
    assert(key(2, true) == 0);
    check_read(4);
    sem_post(&notify_release);
    assert(pthread_join(sender, NULL) == 0);
    assert(notifications == 5);
    assert(connection.sent == 4 && connection.last == 3 && connection.refs == 0);
    assert(replacement.sent == 1 && replacement.last == 4 && replacement.refs == 0);
    send_position_state_callback(NULL);
    assert(notifications == 5);
    current = NULL; /* No connected peripheral: discard, never broadcast. */
    assert(key(2, false) == 0);
    send_position_state_callback(NULL);
    assert(notifications == 5 && position_state_msgq.count == 0);
    current = &replacement;
    notify_error = -ENOTCONN;
    assert(key(2, true) == 0);
    send_position_state_callback(NULL);
    assert(notifications == 6 && replacement.refs == 0);
    assert(central.refs == 0 && disconnected.refs == 0 && invalid.refs == 0);
    return 0;
}
"""
    with tempfile.TemporaryDirectory(prefix="zmk-ble-snapshot-") as tmp:
        executable = str(Path(tmp) / "test-snapshot")
        subprocess.run(
            ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
             "-pthread", "-x", "c", "-", "-o", executable],
            input=harness, text=True, check=True,
        )
        subprocess.run([executable], check=True, timeout=10)
    print("PASS: snapshot reset, idempotence, overflow, advertising gates, unlocked reads/producers/transitions, connection isolation/refcounts, no connection")


if __name__ == "__main__":
    main()
