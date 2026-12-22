# Copyright (c) 2022 The ZMK Contributors
# SPDX-License-Identifier: MIT

if (CONFIG_ZMK_SPLIT_DUAL_ROLE)
  target_sources(app PRIVATE service.c peripheral.c central.c)
elseif (NOT CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
  target_sources(app PRIVATE service.c)
  target_sources(app PRIVATE peripheral.c)
else()
  target_sources(app PRIVATE central.c)
endif()

if (CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_PROXY)
  target_sources(app PRIVATE central_bas_proxy.c)
endif()
target_sources(app PRIVATE extension.c)
