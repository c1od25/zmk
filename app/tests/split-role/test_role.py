"""Host regression for role.c: python3 app/tests/split-role/test_role.py."""

from pathlib import Path
import subprocess
import tempfile


def main():
    # Compile the production implementation with host substitutes for its dependencies.
    source = Path(__file__).resolve().parents[2] / "src/split/role.c"
    production = "\n".join(
        line for line in source.read_text().splitlines() if not line.startswith("#include")
    )
    harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stdatomic.h>
typedef atomic_int atomic_t;
#define atomic_get(p) atomic_load(p)
#define atomic_set(p, v) atomic_store(p, v)
static bool atomic_cas(atomic_t *p, int old, int value) {
    return atomic_compare_exchange_strong(p, &old, value);
}
void zmk_endpoint_clear_reports(void);
""" + production + r"""
static int clears, central_refreshes, peripheral_refreshes;
static int central_rc, peripheral_rc;
static bool expected_role;
static bool held_report;

void zmk_endpoint_clear_reports(void) {
    assert(zmk_split_role_is_central());
    assert(atomic_get(&role_change_in_progress));
    assert(zmk_split_role_set_central(false) == -EALREADY);
    held_report = false;
    clears++;
}
int zmk_split_central_transport_refresh(void) {
    assert(zmk_split_role_is_central() == expected_role);
    if (!expected_role) {
        assert(!held_report);
    }
    assert(zmk_split_role_set_central(!expected_role) == -EALREADY);
    central_refreshes++;
    return central_rc;
}
int zmk_split_peripheral_transport_refresh(void) {
    assert(zmk_split_role_is_central() == expected_role);
    assert(central_refreshes == peripheral_refreshes + 1);
    peripheral_refreshes++;
    return peripheral_rc;
}
int main(void) {
    assert(zmk_split_role_set_central(false) == 0);
    assert(clears == 0 && central_refreshes == 0);

    expected_role = true;
    assert(zmk_split_role_set_central(true) == 0);
    assert(clears == 0 && central_refreshes == 1);
    held_report = true;
    assert(zmk_split_role_set_central(true) == 0);
    assert(held_report && central_refreshes == 1);

    expected_role = false;
    central_rc = -ENODEV;
    assert(zmk_split_role_set_central(false) == 0);
    assert(clears == 1 && !held_report && central_refreshes == 2);
    assert(zmk_split_role_set_central(false) == 0);
    assert(clears == 1 && central_refreshes == 2);

    expected_role = true;
    central_rc = 0;
    peripheral_rc = -EIO;
    assert(zmk_split_role_set_central(true) == -EIO);
    assert(!held_report && clears == 1);

    expected_role = false;
    central_rc = -EIO;
    peripheral_rc = -EINVAL;
    assert(zmk_split_role_set_central(false) == -EIO);
    assert(clears == 2 && central_refreshes == 4 && peripheral_refreshes == 4);
    assert(!atomic_get(&role_change_in_progress));
    return 0;
}
"""
    with tempfile.TemporaryDirectory(prefix="zmk-role-") as tmp:
        executable = str(Path(tmp) / "test-role")
        subprocess.run(
            ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-x", "c", "-", "-o", executable],
            input=harness, text=True, check=True,
        )
        subprocess.run([executable], check=True)
    print("PASS: role transitions, clear ordering, reentrancy, and refresh errors")


if __name__ == "__main__":
    main()
