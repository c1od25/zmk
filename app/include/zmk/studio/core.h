/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <zmk/event_manager.h>

enum zmk_studio_core_lock_state {
    ZMK_STUDIO_CORE_LOCK_STATE_LOCKED = 0,
    ZMK_STUDIO_CORE_LOCK_STATE_UNLOCKED = 1,
};

struct zmk_studio_core_lock_state_changed {
    enum zmk_studio_core_lock_state state;
};

/**
 * @brief Unlock the device from firmware, not only from the `&studio_unlock` binding.
 *
 * The web client cannot prove a physical presence check, so the unlock gesture
 * has to originate on the device. The keymap binding is one source; the dongle
 * screen dialog is the other. `initiate_unlock`/`complete_unlock` below are
 * declared upstream but never implemented, so callers must use this instead.
 */
void zmk_studio_core_unlock_external(void);

struct zmk_studio_core_unlock_requested {};

ZMK_EVENT_DECLARE(zmk_studio_core_lock_state_changed);

enum zmk_studio_core_lock_state zmk_studio_core_get_lock_state(void);

void zmk_studio_core_unlock();
void zmk_studio_core_lock();
void zmk_studio_core_initiate_unlock();
void zmk_studio_core_complete_unlock();

void zmk_studio_core_reschedule_lock_timeout();