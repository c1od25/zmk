"""Run existing snapshot assertions with lifecycle dependencies supplied to its C harness."""

from pathlib import Path
import runpy
import subprocess
from unittest.mock import patch


run = subprocess.run


def with_lifecycle_stubs(args, **kwargs):
    if args[0] == "cc":
        code = kwargs["input"]
        marker = "static uint8_t position_state["
        stubs = """
typedef int atomic_t;
static void atomic_inc(atomic_t *value) { ++*value; }
static bool zmk_split_role_is_central(void) { return false; }
"""
        code = code.replace(marker, stubs + marker, 1)
        code = code.replace("int main(void) {", "int main(void) {\n    (void)service_accepts_commands;\n    owned_split_conn = &connection;", 1)
        code = code.replace("current = &replacement;", "current = &replacement; owned_split_conn = &replacement;")
        kwargs["input"] = code
    return run(args, **kwargs)


if __name__ == "__main__":
    original = Path(__file__).resolve().parents[1] / "split-ble-snapshot/test_snapshot.py"
    with patch("subprocess.run", with_lifecycle_stubs):
        runpy.run_path(str(original), run_name="__main__")
