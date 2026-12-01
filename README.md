# ESL-Panel · DA14585 蓝牙副屏

双图启动版 `2026.11.29`，适用于 HX-ET0240BNID-B-V1.0：DA14585、ST7789、512 KiB FM25Q04 SPI Flash（JEDEC `A1 40 13`）。显示逻辑为 320×240 横屏。板端为 BLE Peripheral / GATT Server，推荐离线 RGB565 底图 + 在线四色脏矩形，避免反复传全屏。LCD GRAM 单页，不支持原子翻页。

- [v1.1build1 镜像和烧录说明](release/v1.1build1/README.md) · [历史双图版](release/esl-panel-dual-boot-20261129/README.md)
- [BLE 资产管理与版本探测](docs/ble-ap/asset-management-v1.md) · [BLE 接口及组包示例](docs/ble-ap/接口参考.md) · [仪表盘 Demo](docs/ble-ap/mixed-dashboard.md)
- [从源码构建、重打包](fwB/README.md) · [第三方版权与分发说明](THIRD_PARTY_NOTICES.md)
- [全包文件 SHA-256](SHA256SUMS.txt)

## 看门狗热修复

修复开机图停留 3000 ms 时，广告前空闲等待触发看门狗、反复重启的问题。停留期间每 250 ms 唤醒 SDK 主循环；不关闭看门狗，不更改配置格式或 BLE 协议。实板已验证持久化的 3000 ms；10000 ms 用 SRAM 测试版验证。已刷过双图版的板建议仅更新应用槽，保留自定义图片和配置。

## 只读连接测试

在仓库根目录用 Windows PowerShell 运行（将地址改为扫描到的 `ESL-Panel` 地址）：

```powershell
py -3 -m pip install bleak
$panel = 'AA:BB:CC:DD:EE:FF'
py -3 -B docs/ble-ap/panel_api_example.py $panel info
```

`info` 仅读取。之后需要写屏时，`--id` 填 `info` 显示的板 ID。灯光、在线局刷及持久化资产用法见接口文档。其他平台请以 Bleak 实际支持的设备标识为准。

## 离线测试

```powershell
py -3 -m pip install pillow
py -3 -B -m unittest discover -s docs/ble-ap -v
```

测试不连接副屏；Pillow 仅用于离线图转换及测试。

## 发布目录

`fwB/` 是固件工程源码、构建与烧录助手；`docs/` 是协议文档、上位机示例和离线测试；`release/` 是原版实板验证镜像、分区文件与素材。完整 Renesas SDK、编译器和 SEGGER 工具需自行获取。不含本机 Flash 备份、运行日志或构建缓存。

## 许可证

自有代码与自制素材以 [Apache License 2.0](LICENSE) 发布。`fwB/config/` 下部分配置头与 `fwB/src/exceptions.c` 派生自 Renesas SDK6，**不受 Apache-2.0 授权**，仍适用 Renesas 原始条款；引导程序沿用社区镜像并已获其作者许可。分发、商用或再发布前请先读 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
