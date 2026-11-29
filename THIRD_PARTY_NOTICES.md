# 版权与公开分发

本仓库的内容分成三类，授权各不相同，分发或再使用前请分别确认。

## 1. 本项目自有代码 —— Apache-2.0

除第 2、3 节列出的材料外，本仓库其余内容（`fwB/src/`、`fwB/peripheral/`、`fwB/*.py`、`docs/ble-ap/*.py` 及文档）为

> Copyright 2026 Huang22333

并以 [Apache License 2.0](LICENSE) 授权。自有源文件顶部均有对应 SPDX 标识：

```text
SPDX-License-Identifier: Apache-2.0
```

## 2. Renesas SmartBond SDK6 派生文件 —— 不受 Apache-2.0 授权

下列文件派生自 Renesas SDK 6.0.24.1464，保留 Renesas 原始版权与限制，不能按 Apache-2.0 再授权：

- `fwB/config/da14585_config_advanced.h`、`da14585_config_basic.h`
- `fwB/config/da1458x_config_advanced.h`、`da1458x_config_basic.h`
- `fwB/config/user_callback_config.h`、`user_config.h`、`user_modules_config.h`、`user_profiles_config.h`
- `fwB/src/exceptions.c`

这些文件头已注明 "Modifications for ESL-Panel, 2026"。Renesas 条款（[全文](notices/Renesas-SDK6.txt)）只授予"随 Renesas 产品使用"的个人、非独占、不可转让、不可再许可的权利，并明确不附加再分发权。因此：

- 上述文件随本仓库存在，仅为复现本项目的构建；
- 第三方若要构建，应自行从 [Renesas 官方入口](https://lpccs-docs.renesas.com/Tutorial_SDK6/introduction.html) 获取 SDK，并遵守其条款；
- 本仓库不附带完整 SDK、ARM 工具链或 SEGGER 工具。

## 3. 二进制镜像与美术素材

`release/esl-panel-dual-boot-20261129/` 下的 `.img`、`.bin`、`.rgb565`、`.eli`、`-preview.png` 是实板验证过的产物：

| 材料 | 来源与状态 |
|---|---|
| 应用固件（两个应用槽） | 由本仓库源码构建，随本项目按 Apache-2.0 分发 |
| 二级引导程序（Flash `0x0`–`0x18A7`，6312 字节） | 沿用社区参考镜像 `community_419.bin` 的 AN-B-001 引导区；该镜像提供者已许可本项目使用，属作者与该提供者之间的直接约定，本仓库不另行主张权利 |
| 开机介绍图 `boot-intro.eli` / `boot-preview.png` | 本项目自制（生成图 + 自行排版），按 Apache-2.0 分发 |
| 离线底图 `offline.rgb565` / `offline-preview.png` | 本项目自制（生成图，无第三方著作权），按 Apache-2.0 分发 |
| 仪表盘等示例预览图 | 由 `docs/ble-ap/*.py` 生成的合成图形，按 Apache-2.0 分发 |

⚠️ 引导程序的许可来自作者与社区镜像提供者的直接约定，没有书面许可证文本随包。若你从第三方获得本仓库并计划商用或再分发镜像，请自行确认这一链条，或改用你自己构建的引导区。

## 4. 第三方组件（SDK 内部依赖）

| 组件 | 许可 | 声明 |
|---|---|---|
| Arm/CMSIS | BSD-3-Clause | [arm_license.txt](notices/arm_license.txt) |
| micro-ecc | BSD-2-Clause | [micro_ecc_license.txt](notices/micro_ecc_license.txt) |
| axTLS AES | BSD-3-Clause | [sw_aes_license.txt](notices/sw_aes_license.txt) |
| ChaCha20 | CC0-1.0 | [chacha20_license.txt](notices/chacha20_license.txt) |
| CRC32 (Gary S. Brown) | 无限制使用 | [crc32_license.txt](notices/crc32_license.txt) |
| Renesas SDK6 | 受限许可，见第 2 节 | [Renesas-SDK6.txt](notices/Renesas-SDK6.txt) |

已编译的固件镜像链接了上述部分组件，二进制分发时这些声明必须随附；`notices/` 目录即用于履行该义务。

## 5. 使用风险

本项目是个人对市售电子价签硬件的固件改造，与 Renesas、面板厂商均无隶属关系。刷写前请自行备份原厂 Flash，刷坏自负。
