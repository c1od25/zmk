# ErgoAstra changes to ZMK

**English** | [简体中文](ERGOASTRA.zh-CN.md)

> [!IMPORTANT]
> AI models wrote all current project documentation. Human editing and proofreading are still pending. The documentation may contain errors or omissions. Read it critically and verify key details before taking action. Human editors will revise and proofread the documents in stages.

> **RF performance:** It has not been verified that radio performance meets the intended requirements. No claims are made about range, latency, throughput or reliability.

[Project](https://github.com/c1od25/ErgoAstra) · [Contributor setup](https://github.com/c1od25/ErgoAstra/blob/main/doc/DEVELOPMENT.md) · [Review the changes](https://github.com/c1od25/zmk/compare/268b1b1e82150460f00fd701bcd08583d5c75d29...ergoastra/product)

This independent branch shares the history of [ZMK](https://github.com/zmkfirmware/zmk) through `268b1b1e`. Only the product delta under `app/` and this guide are added. The AI writing notice applies to ErgoAstra documentation, not upstream materials. The branch retains upstream infrastructure and its original [MIT license](LICENSE).

## What changed

- [Split roles](app/src/split/role.c) and [Bluetooth central](app/src/split/bluetooth/central.c): optional runtime role selection for BLE and connection lifecycle handling. Wired UART roles stay fixed.
- [Matrix scanning](app/module/drivers/kscan/kscan_gpio_matrix.c): defer blocking GPIO operations to a workqueue and allow retry after a GPIO error.
- [USB HID](app/src/usb_hid.c): queue reports and restore the latest state after endpoint congestion.
- [Keymap](app/src/keymap.c) and [Studio RPC](app/src/studio/rpc.c): delegate selected layer actions and support an external transport implementation.

## Contribution boundaries

Keep board-specific code and radio drivers in external modules. Follow the [ZMK clean-room rules](https://zmk.dev/docs/development/contributing/clean-room) for all contributions, including AI assistance. Do not study GPL source or reuse non-MIT code when developing ZMK features.

A limited historical review found no explicit evidence of GPL reuse. The origins of two earlier linker expansions could not be confirmed; the current tree uses the upstream linker scripts. This is not a certification of historical compliance or of external modules. No upstream acceptance is implied.
