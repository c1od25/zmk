"""Check production command admission/stamping/snapshots at lifecycle interleavings."""

from test_lifecycle import ROOT, compile_run, function


def main():
    service = (ROOT / "bluetooth/service.c").read_text()
    code = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/types.h>
#define IS_ENABLED(x) x
#define CONFIG_ZMK_SPLIT_DUAL_ROLE 1
#define LOG_DBG(...) ((void)0)
#define K_FOREVER -1
#define BT_ATT_ERR_WRITE_NOT_PERMITTED 1
#define BT_ATT_ERR_INVALID_OFFSET 2
#define BT_GATT_ERR(x) (-(x))
typedef int atomic_t;
typedef uint8_t zmk_hid_indicators_t;
static int position_state_mutex;
static void (*after_unlock)(void);
static void k_mutex_lock(int *m, int timeout) { assert(!*m); *m = 1; }
static void k_mutex_unlock(int *m) {
    assert(*m); *m = 0;
    if (after_unlock) { void (*hook)(void) = after_unlock; after_unlock = NULL; hook(); }
}
static int atomic_get(atomic_t *v) { assert(position_state_mutex); return *v; }
static void atomic_inc(atomic_t *v) { assert(position_state_mutex); ++*v; }
static bool role, position_state_active;
static bool zmk_split_role_is_central(void) { assert(position_state_mutex); return role; }
static atomic_t service_generation;
static int indicators_generation, layout_generation;
static uint8_t hid_indicators, selected_phys_layout, position_state[16];
static int position_state_msgq;
static void k_msgq_purge(int *q) { assert(position_state_mutex); }
struct bt_conn { int unused; };
struct bt_gatt_attr { int unused; };
struct k_work { int unused; };
static struct k_work split_svc_update_indicators_work, split_svc_select_phys_layout_work;
static int k_work_submit(struct k_work *work) { assert(!position_state_mutex); return 0; }
enum { ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_HID_INDICATORS,
       ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_PHYSICAL_LAYOUT };
struct zmk_split_transport_central_command {
    int type;
    union {
        struct { uint8_t indicators; } set_hid_indicators;
        struct { uint8_t layout_idx; } set_physical_layout;
    } data;
};
static int zmk_split_transport_peripheral_bt(void) { return 1; }
static int received, last_value;
static void zmk_split_transport_peripheral_command_handler(int transport,
        struct zmk_split_transport_central_command cmd) {
    assert(!position_state_mutex); received++;
    last_value = cmd.type == ZMK_SPLIT_TRANSPORT_CENTRAL_CMD_TYPE_SET_HID_INDICATORS
        ? cmd.data.set_hid_indicators.indicators : cmd.data.set_physical_layout.layout_idx;
}
"""
    for name in ["service_accepts_commands", "zmk_split_bt_service_set_enabled",
                 "split_svc_update_indicators", "split_svc_select_phys_layout",
                 "split_svc_update_indicators_callback", "split_svc_select_phys_layout_callback"]:
        code += function(service, name)
    code += r"""
static void cycle(void) {
    zmk_split_bt_service_set_enabled(false);
    zmk_split_bt_service_set_enabled(true);
}
static void replace_pending(void) {
    uint8_t value = 9;
    assert(split_svc_update_indicators(NULL, NULL, &value, 1, 0, 0) == 1);
    assert(split_svc_select_phys_layout(NULL, NULL, &value, 1, 0, 0) == 1);
}
int main(void) {
    uint8_t value = 2;
    assert(split_svc_update_indicators(NULL, NULL, &value, 1, 0, 0) == -1);
    assert(split_svc_select_phys_layout(NULL, NULL, &value, 1, 0, 0) == -1);
    assert(!position_state_mutex && !hid_indicators && !selected_phys_layout);
    zmk_split_bt_service_set_enabled(true);
    assert(split_svc_update_indicators(NULL, NULL, &value, 2, 0, 0) == -2);
    assert(split_svc_select_phys_layout(NULL, NULL, &value, 0, 0, 0) == -2);
    assert(!position_state_mutex);
    /* Disable/enable occurs at the first possible boundary after admission and stamping. */
    after_unlock = cycle;
    assert(split_svc_update_indicators(NULL, NULL, &value, 1, 0, 0) == 1);
    assert(indicators_generation != service_generation);
    split_svc_update_indicators_callback(NULL);
    assert(!received);
    after_unlock = cycle;
    assert(split_svc_select_phys_layout(NULL, NULL, &value, 1, 0, 0) == 1);
    assert(layout_generation != service_generation);
    split_svc_select_phys_layout_callback(NULL);
    assert(!received);
    assert(split_svc_update_indicators(NULL, NULL, &value, 1, 0, 0) == 1);
    after_unlock = replace_pending;
    split_svc_update_indicators_callback(NULL);
    assert(received == 1 && last_value == 2 && hid_indicators == 9);
    assert(split_svc_select_phys_layout(NULL, NULL, &value, 1, 0, 0) == 1);
    after_unlock = replace_pending;
    split_svc_select_phys_layout_callback(NULL);
    assert(received == 2 && last_value == 2 && selected_phys_layout == 9);
    role = true;
    assert(split_svc_update_indicators(NULL, NULL, &value, 1, 0, 0) == -1);
    assert(split_svc_select_phys_layout(NULL, NULL, &value, 1, 0, 0) == -1);
    split_svc_update_indicators_callback(NULL);
    split_svc_select_phys_layout_callback(NULL);
    assert(received == 2 && !position_state_mutex);
    return 0;
}
"""
    compile_run(code)
    print("PASS: locked admission, payload/generation stamping, stale epochs, immutable snapshots, error unlocks")


if __name__ == "__main__":
    main()
