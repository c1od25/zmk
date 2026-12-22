/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

enum zmk_activity_state { ZMK_ACTIVITY_ACTIVE, ZMK_ACTIVITY_IDLE, ZMK_ACTIVITY_SLEEP };

enum zmk_activity_state zmk_activity_get_state(void);

/* A board policy may override the default false to suppress idle and sleep.
 * Called from the activity workqueue; must not block. */
bool zmk_activity_should_stay_active(void);

/* A board may provide a runtime idle timeout. Zero disables the idle tier. */
uint32_t zmk_activity_idle_timeout_ms(void);
