# Copyright (c) 2025 The ZMK Contributors
# SPDX-License-Identifier: MIT

target_sources(app PRIVATE wired.c)

if (CONFIG_ZMK_SPLIT_DUAL_ROLE)
  target_sources(app PRIVATE central.c peripheral.c)
elseif (CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
  target_sources(app PRIVATE central.c)
else()
  target_sources(app PRIVATE peripheral.c)
endif()