# ErgoAstra 对 ZMK 的修改

[English](ERGOASTRA.md) | **简体中文**

> [!IMPORTANT]
> 本项目当前所有文档均由 AI 模型编写，尚未完成人工修改与校对。内容可能存在错误或遗漏，请仔细甄别，并在操作前核实关键信息。后续将逐步完成人工修改与校对。

> **射频性能：尚未验证射频性能是否符合预期。** 暂不对通信距离、时延、吞吐量或可靠性作出承诺。

[项目主页](https://github.com/c1od25/ErgoAstra/blob/main/README.zh-CN.md) · [贡献者环境搭建](https://github.com/c1od25/ErgoAstra/blob/main/doc/DEVELOPMENT.zh-CN.md) · [查看改动](https://github.com/c1od25/zmk/compare/268b1b1e82150460f00fd701bcd08583d5c75d29...ergoastra/product)

本分支基于 [ZMK](https://github.com/zmkfirmware/zmk) 的 `268b1b1e` 独立维护，保留此前的上游历史，仅添加 `app/` 下的产品改动及本指南。AI 编写声明仅针对 ErgoAstra 文档。上游原有资料、基础设施与 [MIT 许可](LICENSE) 保持不变。

## 核心改动

- [分体角色](app/src/split/role.c)和[蓝牙中心端](app/src/split/bluetooth/central.c)：支持在运行时选择蓝牙角色并管理连接生命周期。有线 UART 仍采用固定角色。
- [矩阵扫描](app/module/drivers/kscan/kscan_gpio_matrix.c)：将可能阻塞的 GPIO 操作移至工作队列，支持 GPIO 出错后重试。
- [USB HID](app/src/usb_hid.c)：报告排队，并在端点拥塞后恢复最近状态。
- [键图](app/src/keymap.c)与 [Studio RPC](app/src/studio/rpc.c)：允许委托部分图层操作，并支持外部传输实现。

## 贡献边界

板级代码与无线驱动应放在外部模块。包括使用 AI 辅助的工作在内，所有贡献均须遵守 [ZMK 洁净室规则](https://zmk.dev/docs/development/contributing/clean-room)。开发 ZMK 功能时不得研读 GPL 源码或复用非 MIT 代码。

有限的历史审阅未发现明确复用 GPL 源码的证据。早期两处链接脚本展开代码的来源无法确认，当前代码已恢复为上游链接脚本。该审阅无法证明全部历史与外部模块合规，也不代表上游已经接受这些改动。
