/*
 * Copyright (c) 2026 Lab ESB demo
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <zephyr/sys/util.h>
#include <zephyr/sys/atomic.h>

#ifdef __cplusplus
extern "C" {
#endif

#if IS_ENABLED(CONFIG_ZMK_SPLIT_DUAL_ROLE)

bool zmk_split_role_is_central(void);
int zmk_split_role_set_central(bool central);

#else

static inline bool zmk_split_role_is_central(void) {
    return !IS_ENABLED(CONFIG_ZMK_SPLIT) || IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL);
}

static inline int zmk_split_role_set_central(bool central) {
    ARG_UNUSED(central);
    return 0;
}

#endif

#ifdef __cplusplus
}
#endif
