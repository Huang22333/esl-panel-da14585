# ESL-Panel v1.1build1

适用于 HX-ET0240BNID-B-V1.0（DA14585、ST7789、512 KiB SPI Flash，JEDEC `A1 40 13`）。新版 320×240、16 色 ELI1 介绍图同时写入随固件的默认槽和独立启动图槽；RGB565 底图不变。

![16 色启动图预览](boot-preview.png)

- **全新安装**：`complete-0x00000.img` 写到 `0x00000`，包含引导、固件和两张图，覆盖 `0x00000–0x73FFF`，保留 `0x74000` 起的配置。
- **已有设备**：备份后，可仅更新 `firmware-0x00000.img`（写入 `0x00000`，擦除 `0x00000–0x38FFF`）。如板上已有独立启动图，它仍优先于随固件的默认图；要同步更新它，可通过 BLE 上传 `boot-intro.eli`，或将 `boot-intro-0x6A000.img` 写至 `0x6A000`（擦除 `0x6A000–0x73FFF`）。`esl.bin` 是 SRAM 应用，不可当作完整 Flash 镜像刷写。
- 连接后读取 GATT `0008`，预期为 `01 01 1f 00 01 00 00 00`。四位鉴权支持重复执行，支持离线底图回读、启动图读写、广播名修改、启动时长回读。

[接线和 SWD 备份](../esl-panel-dual-boot-20261129/README.md) · [BLE 协议](../../docs/ble-ap/asset-management-v1.md)

构建及镜像 CRC 校验、28 项上位机测试均通过。换图后的发布镜像未重新烧板验证。
