"""Host-only regression tests compiling extracted production functions, no Zephyr build."""

from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2] / "src/split"


def function(source, name):
    start = source.index(name + "(")
    start = source.rfind("\n", 0, start) + 1
    brace = source.index("{", start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end] + "\n"


def compile_run(code):
    with tempfile.TemporaryDirectory(prefix="zmk-scoped-lifecycle-") as tmp:
        exe = str(Path(tmp) / "test")
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-Wno-unused-parameter", "-Wno-sign-compare", "-x", "c", "-",
                        "-o", exe], input=code, text=True, check=True)
        subprocess.run([exe], check=True, timeout=10)


COMMON = r"""
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#define IS_ENABLED(x) x
#define CONFIG_ZMK_SPLIT_DUAL_ROLE 1
#define CONFIG_ZMK_SPLIT_CENTRAL_BATTERY_CACHE 1
#define CONFIG_ZMK_INPUT_SPLIT 0
#define CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING 1
#define CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS 0
#define ZMK_SPLIT_CENTRAL_PERIPHERAL_COUNT 2
#define ZMK_SPLIT_BLE_PERIPHERAL_COUNT 2
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BIT(n) (1u << (n))
#define WRITE_BIT(x,n,v) ((x) = ((x) & ~BIT(n)) | ((v) ? BIT(n) : 0))
#define LOG_DBG(...) ((void)0)
#define LOG_WRN(...) ((void)0)
#define LOG_ERR(...) ((void)0)
#define K_FOREVER -1
#define K_NO_WAIT 0
struct k_work { int unused; };
static int k_uptime_get(void) { return 0; }
static bool role = true;
static bool zmk_split_role_is_central(void) { return role; }
enum { ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_KEY_POSITION_EVENT,
       ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_BATTERY_EVENT,
       ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_SENSOR_EVENT };
struct zmk_split_transport_peripheral_event {
    int type;
    union {
        struct { uint32_t position; bool pressed; } key_position_event;
        struct { uint8_t level; } battery_event;
        struct { int sensor_index, channel_data; } sensor_event;
    } data;
};
struct zmk_position_state_changed { int source, position, state, timestamp; };
struct zmk_peripheral_battery_state_changed { int source, state_of_charge; };
struct zmk_sensor_event { int sensor_index, channel_data_size, timestamp, channel_data[1]; };
static int presses, releases, batteries;
static int raise_zmk_position_state_changed(struct zmk_position_state_changed ev) {
    assert(ev.source >= 0 && ev.source < 2);
    if (ev.state) presses++; else releases++;
    return 0;
}
static int raise_zmk_peripheral_battery_state_changed(struct zmk_peripheral_battery_state_changed ev) {
    assert(ev.source >= 0 && ev.source < 2); batteries++; return 0;
}
static int raise_zmk_sensor_event(struct zmk_sensor_event ev) { return 0; }
struct zmk_split_transport_central { int unused; };
static struct zmk_split_transport_central bt_central, other;
static const struct zmk_split_transport_central *active_transport = &bt_central;
static uint8_t peripheral_battery_levels[2];
"""


def test_central():
    generic = (ROOT / "central.c").read_text()
    bt = (ROOT / "bluetooth/central.c").read_text()
    handler = function(generic, "zmk_split_transport_central_peripheral_event_handler")
    code = COMMON + handler + r"""
#define POSITION_STATE_DATA_LEN 16
enum peripheral_slot_state { PERIPHERAL_SLOT_STATE_OPEN, PERIPHERAL_SLOT_STATE_CONNECTING,
    PERIPHERAL_SLOT_STATE_CONNECTED, PERIPHERAL_SLOT_STATE_DISCONNECTING,
    PERIPHERAL_SLOT_STATE_DISCONNECTED };
struct bt_conn { int refs; };
struct params { unsigned value_handle; };
struct peripheral_slot {
    enum peripheral_slot_state state;
    struct bt_conn *conn;
    uint32_t generation;
    struct params discover_params, sub_discover_params, subscribe_params, sensor_subscribe_params,
                  batt_lvl_subscribe_params, batt_lvl_read_params;
    unsigned run_behavior_handle, selected_physical_layout_handle;
    uint8_t position_state[16], changed_positions[16];
};
static struct peripheral_slot peripherals[2];
static uint8_t delivered_positions[2][16];
static int peripheral_event_mutex;
static void k_mutex_lock(int *m, int timeout) { ++*m; }
static void k_mutex_unlock(int *m) { assert(*m > 0); --*m; }
static bool is_enabled = true, available = true;
static bool lab_mode_ble_transport_available(void) { return available; }
static struct bt_conn *bt_conn_ref(struct bt_conn *conn) { conn->refs++; return conn; }
static void bt_conn_unref(struct bt_conn *conn) { assert(conn->refs > 0); conn->refs--; }
struct peripheral_event_wrapper {
    uint8_t source;
    uint32_t generation;
    struct zmk_split_transport_peripheral_event event;
};
static struct { struct peripheral_event_wrapper ev; bool full; } peripheral_event_msgq;
static int k_msgq_get(void *q, void *ev, int timeout) {
    if (!peripheral_event_msgq.full) return -ENOMSG;
    memcpy(ev, &peripheral_event_msgq.ev, sizeof(peripheral_event_msgq.ev));
    peripheral_event_msgq.full = false; return 0;
}
static void clear_peripheral_events(int index);
static int start_scanning(void) { return 0; }
static int stop_scanning(void) { return 0; }
static int disconnects;
#define BT_HCI_ERR_REMOTE_USER_TERM_CONN 0x13
static int bt_conn_disconnect(struct bt_conn *conn, int reason) {
    assert(conn->refs == 2); disconnects++; return 0;
}
#define BT_ADDR_LE_STR_LEN 32
static int bt_conn_get_dst(struct bt_conn *conn) { return 0; }
static void bt_addr_le_to_str(int addr, char *buf, int size) { buf[0] = 0; }
static struct k_work finalize_disconnected_work, notify_status_work;
static int status_submissions;
static int k_work_submit(struct k_work *work) { status_submissions++; return 0; }
"""
    for name in ["central_accepts_work", "peripheral_slot_index_for_conn", "release_peripheral_slot",
                 "release_peripheral_slot_for_conn", "confirm_peripheral_slot_conn",
                 "finalize_disconnected_slots", "split_central_disconnected", "split_central_bt_set_enabled",
                 "peripheral_event_work_callback", "clear_peripheral_events"]:
        # Find definitions, skipping forward declarations.
        source = bt
        while source.index(";", source.index(name + "(")) < source.index("{", source.index(name + "(")):
            source = source[source.index(";", source.index(name + "(")) + 1:]
        code += function(source, name)
    code += r"""
static void queue_key(int source, uint32_t generation, bool pressed) {
    peripheral_event_msgq.ev = (struct peripheral_event_wrapper){
        .source = source, .generation = generation,
        .event = {.type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_KEY_POSITION_EVENT,
                  .data.key_position_event = {.position = 7, .pressed = pressed}}};
    peripheral_event_msgq.full = true;
}
int main(void) {
    struct zmk_split_transport_peripheral_event battery = {
        .type = ZMK_SPLIT_TRANSPORT_PERIPHERAL_EVENT_TYPE_BATTERY_EVENT,
        .data.battery_event.level = 80};
    assert(zmk_split_transport_central_peripheral_event_handler(&bt_central, 234, battery) == -EINVAL);
    assert(zmk_split_transport_central_peripheral_event_handler(&bt_central, 2, battery) == -EINVAL);
    assert(zmk_split_transport_central_peripheral_event_handler(&other, 0, battery) == -EINVAL);
    active_transport = NULL;
    assert(zmk_split_transport_central_peripheral_event_handler(NULL, 0, battery) == -EINVAL);
    active_transport = &bt_central;
    assert(batteries == 0);
    assert(zmk_split_transport_central_peripheral_event_handler(&bt_central, 1, battery) == 0);
    assert(peripheral_battery_levels[1] == 80);
    struct bt_conn peer = {.refs = 1}, host = {.refs = 1};
    peripherals[0].conn = &peer;
    peripherals[0].state = PERIPHERAL_SLOT_STATE_CONNECTED;
    peripherals[0].generation = 5;
    peripherals[0].subscribe_params.value_handle = 123;
    assert(peripheral_slot_index_for_conn(&host) == -EINVAL);
    assert(peripheral_slot_index_for_conn(NULL) == -EINVAL);
    split_central_disconnected(&host, 0);
    assert(batteries == 1 && status_submissions == 0 && host.refs == 1);
    queue_key(0, 5, true);
    peripheral_event_work_callback(NULL);
    assert(presses == 1 && delivered_positions[0][0] == 128);
    queue_key(0, 5, true); /* Full queue cannot prevent synchronous release. */
    assert(split_central_bt_set_enabled(false) == 0);
    assert(releases == 1 && disconnects == 1 && peer.refs == 1);
    assert(peripherals[0].conn == &peer);
    assert(peripherals[0].state == PERIPHERAL_SLOT_STATE_DISCONNECTING);
    assert(peripherals[0].subscribe_params.value_handle == 123);
    assert(confirm_peripheral_slot_conn(&peer) == -EINVAL);
    active_transport = &other;
    assert(split_central_bt_set_enabled(true) == 0);
    peripheral_event_work_callback(NULL);
    assert(presses == 1 && releases == 1);
    split_central_disconnected(&peer, 0);
    assert(peer.refs == 1 && peripherals[0].state == PERIPHERAL_SLOT_STATE_DISCONNECTED);
    finalize_disconnected_slots(NULL);
    assert(peer.refs == 0 && peripherals[0].conn == NULL);
    assert(peripherals[0].state == PERIPHERAL_SLOT_STATE_OPEN);
    assert(peripherals[0].subscribe_params.value_handle == 0);
    active_transport = &bt_central;
    peripherals[0].state = PERIPHERAL_SLOT_STATE_CONNECTED;
    queue_key(0, 5, true); /* Previous connection's queued work. */
    peripheral_event_work_callback(NULL);
    assert(presses == 1);
    queue_key(255, 5, true);
    peripheral_event_work_callback(NULL);
    role = false;
    queue_key(0, peripherals[0].generation, true);
    peripheral_event_work_callback(NULL);
    assert(presses == 1);
    return 0;
}
"""
    compile_run(code)


def test_peer_selection():
    peripheral = (ROOT / "bluetooth/peripheral.c").read_text()
    code = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define IS_ENABLED(x) x
#define CONFIG_ZMK_BLE_HID HID_IMAGE
#define K_FOREVER -1
#define LOG_DBG(...) ((void)0)
#define LOG_WRN(...) ((void)0)
#define BT_HCI_ERR_ADV_TIMEOUT 0x3c
#define BT_HCI_ERR_REMOTE_USER_TERM_CONN 0x13
#define BT_CONN_TYPE_LE 1
#define BT_ADDR_LE_STR_LEN 32
#define BT_CONN_STATE_CONNECTED 1
#define BT_CONN_ROLE_PERIPHERAL 1
struct bt_conn_info { int state, role; };
struct bt_conn { struct bt_conn_info info; int refs; bool subscribed; };
static int bt_conn_get_info(struct bt_conn *c, struct bt_conn_info *i) { *i = c->info; return 0; }
static struct bt_conn *bt_conn_ref(struct bt_conn *c) { c->refs++; return c; }
static void bt_conn_unref(struct bt_conn *c) { assert(c->refs > 0); c->refs--; }
static struct bt_conn *owned_split_conn;
static bool enabled, is_connected, low_duty_advertising;
static int split_conn_mutex;
static void k_mutex_lock(int *m, int timeout) { assert(!*m); *m = 1; }
static void k_mutex_unlock(int *m) { assert(*m); *m = 0; }
static bool lab_mode_ble_transport_available(void) { return true; }
struct k_work { int unused; };
static struct k_work advertising_work;
static int k_work_submit(struct k_work *w) { return 0; }
struct zmk_split_peripheral_status_changed { bool connected; };
static int raise_zmk_split_peripheral_status_changed(struct zmk_split_peripheral_status_changed e) { return 0; }
static int bt_conn_get_dst(struct bt_conn *c) { return 0; }
static void bt_addr_le_to_str(int a, char *b, int size) { b[0] = 0; }
static int disconnects;
static struct bt_conn *last_disconnected, *current;
static int bt_conn_disconnect(struct bt_conn *c, int reason) {
    assert(!split_conn_mutex); disconnects++; last_disconnected = c; return 0;
}
static void bt_conn_foreach(int type, void (*cb)(struct bt_conn *, void *), void *data) {
    if (current) cb(current, data);
}
static void zmk_split_bt_service_set_enabled(bool en) { assert(split_conn_mutex); }
static int bt_le_adv_stop(void) { return 0; }
"""
    for name in ["connected", "disconnected", "find_first_conn", "split_peripheral_bt_set_enabled"]:
        code += function(peripheral, name)
    code += r"""
int main(void) {
    struct bt_conn host = {.info = {1, 1}}, peer = {.info = {1, 1}};
    struct bt_conn other = {.info = {1, 0}, .subscribed = true};
    struct bt_conn *selected = NULL;
    find_first_conn(&host, &selected); find_first_conn(&other, &selected);
    assert(!selected && host.refs == 0 && other.refs == 0);
    assert(split_peripheral_bt_set_enabled(true) == 0);
    connected(&other, 0);
    assert(!owned_split_conn);
    current = &peer;
    connected(&peer, BT_HCI_ERR_ADV_TIMEOUT);
    assert(!owned_split_conn && peer.refs == 0 && disconnects == 0);
    connected(&peer, 0); /* No CCC, including failed subscription. */
    if (HID_IMAGE) {
        assert(!owned_split_conn && peer.refs == 0);
        split_peripheral_bt_set_enabled(false);
        connected(&host, 0); /* Late host link is not ours. */
        assert(disconnects == 0 && host.refs == 0);
        return 0;
    }
    assert(owned_split_conn == &peer && peer.refs == 1);
    split_peripheral_bt_set_enabled(true);
    assert(peer.refs == 1 && disconnects == 0);
    disconnected(&host, 0);
    assert(owned_split_conn == &peer && is_connected);
    split_peripheral_bt_set_enabled(false);
    assert(disconnects == 1 && last_disconnected == &peer && peer.refs == 1);
    disconnected(&peer, 0);
    assert(!owned_split_conn && peer.refs == 0);
    connected(&peer, 0); /* Completion of an advertisement stopped by disable. */
    assert(disconnects == 2 && last_disconnected == &peer && peer.refs == 1);
    assert(!is_connected);
    disconnected(&peer, 0);
    assert(!owned_split_conn && peer.refs == 0);
    return 0;
}
"""
    for hid in [0, 1]:
        compile_run(f"#define HID_IMAGE {hid}\n" + code)


def test_service_commands():
    service = (ROOT / "bluetooth/service.c").read_text()
    peripheral = (ROOT / "peripheral.c").read_text()
    code = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#define IS_ENABLED(x) x
#define CONFIG_ZMK_SPLIT_DUAL_ROLE 1
#define CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS 0
#define LOG_DBG(...) ((void)0)
#define LOG_ERR(...) ((void)0)
#define LOG_WRN(...) ((void)0)
typedef int atomic_t;
static int atomic_get(atomic_t *p) { return *p; }
static bool role, position_state_active;
static bool zmk_split_role_is_central(void) { return role; }
static atomic_t service_generation;
static int layout_generation;
static uint8_t selected_phys_layout;
static int position_state_mutex;
#define K_FOREVER -1
static void k_mutex_lock(int *m, int timeout) { assert(!*m); *m = 1; }
static void k_mutex_unlock(int *m) { assert(*m); *m = 0; }
struct k_work { int unused; };
struct status { bool enabled; };
static bool enabled = true;
static struct status get_status(void) { return (struct status){enabled}; }
struct api { struct status (*get_status)(void); };
struct zmk_split_transport_peripheral { struct api *api; };
static struct api api = {.get_status = get_status};
static struct zmk_split_transport_peripheral bt = {.api = &api}, other = {.api = &api};
static struct zmk_split_transport_peripheral *peripheral_active_transport = &bt;
static struct zmk_split_transport_peripheral *zmk_split_transport_peripheral_bt(void) { return &bt; }
enum { ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_INVOKE_BEHAVIOR,
       ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_PHYSICAL_LAYOUT };
struct zmk_split_transport_central_command {
    int type;
    union {
        struct { int param1, param2, position, state; char *behavior_dev; } invoke_behavior;
        struct { uint8_t layout_idx; } set_physical_layout;
    } data;
};
struct zmk_behavior_binding { int param1, param2; char *behavior_dev; };
struct zmk_behavior_binding_event { int position, timestamp; };
static int k_uptime_get(void) { return 0; }
static int behavior_keymap_binding_pressed(struct zmk_behavior_binding *b,
                                          struct zmk_behavior_binding_event e) { return 0; }
static int behavior_keymap_binding_released(struct zmk_behavior_binding *b,
                                           struct zmk_behavior_binding_event e) { return 0; }
static int selections;
static int zmk_physical_layouts_select(int idx) { assert(idx == 2); selections++; return 0; }
"""
    code += function(peripheral, "zmk_split_transport_peripheral_command_handler")
    code += function(service, "service_accepts_commands")
    code += function(service, "split_svc_select_phys_layout_callback")
    code += r"""
int main(void) {
    selected_phys_layout = 2;
    position_state_active = true;
    service_generation = layout_generation = 3;
    split_svc_select_phys_layout_callback(0);
    assert(selections == 1);
    service_generation += 2; /* Disable/re-enable while work is pending. */
    split_svc_select_phys_layout_callback(0);
    assert(selections == 1);
    layout_generation = service_generation;
    role = true;
    split_svc_select_phys_layout_callback(0);
    assert(selections == 1);
    role = false;
    peripheral_active_transport = &other;
    split_svc_select_phys_layout_callback(0);
    assert(selections == 1);
    peripheral_active_transport = &bt;
    enabled = false;
    split_svc_select_phys_layout_callback(0);
    assert(selections == 1);
    enabled = true;
    split_svc_select_phys_layout_callback(0);
    assert(selections == 2);
    return 0;
}
"""
    compile_run(code)


if __name__ == "__main__":
    test_central()
    test_peer_selection()
    test_service_commands()
    print("PASS: source bounds, slot retention, synchronous releases, stale generations/role, peer refs, command gates")
