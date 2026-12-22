/*
 * Copyright (c) 2026 Lab ESB demo
 * SPDX-License-Identifier: MIT
 */

#include <zmk/split/role.h>
#include <zmk/endpoints.h>

#include <errno.h>

static atomic_t central_role;
static atomic_t role_change_in_progress;

bool zmk_split_role_is_central(void) { return atomic_get(&central_role) != 0; }

int zmk_split_role_set_central(bool central) {
    if (zmk_split_role_is_central() == central) {
        return 0;
    }

    /* Refresh callbacks can synchronously re-enter role selection. */
    if (!atomic_cas(&role_change_in_progress, 0, 1)) {
        return -EALREADY;
    }

    if (!central) {
        /* The old endpoint can only send releases while we are still central. */
        zmk_endpoint_clear_reports();
    }

    atomic_set(&central_role, central);

    extern int zmk_split_central_transport_refresh(void);
    extern int zmk_split_peripheral_transport_refresh(void);

    // Refresh both sides: the now-active role selects its first available
    // transport, and the now-inactive role releases whatever it held.
    int rc = zmk_split_central_transport_refresh();
    int peripheral_rc = zmk_split_peripheral_transport_refresh();
    atomic_set(&role_change_in_progress, 0);

    if (rc < 0 && rc != -ENODEV) {
        return rc;
    }
    return peripheral_rc < 0 && peripheral_rc != -ENODEV ? peripheral_rc : 0;
}
