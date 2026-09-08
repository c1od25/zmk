/*
 * Copyright (c) 2026 Lab ESB demo
 * SPDX-License-Identifier: MIT
 */

#include <zmk/split/role.h>

#include <errno.h>

static bool central_role;

bool zmk_split_role_is_central(void) { return central_role; }

int zmk_split_role_set_central(bool central) {
    if (central_role == central) {
        return 0;
    }

    central_role = central;

    extern int zmk_split_central_transport_refresh(void);
    extern int zmk_split_peripheral_transport_refresh(void);

    // Refresh both sides: the now-active role selects its first available
    // transport, and the now-inactive role releases whatever it held.
    zmk_split_central_transport_refresh();
    zmk_split_peripheral_transport_refresh();

    return 0;
}
