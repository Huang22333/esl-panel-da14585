# DA14585 双图启动版固件构建

需要 Windows、Python 3.10+、xPack ARM GNU GCC 12.2.1，以及 Renesas SmartBond SDK `6.0.24.1464`。[Renesas SDK6 官方入口](https://lpccs-docs.renesas.com/Tutorial_SDK6/introduction.html)。不需要 Keil；链接时使用 SDK 自带的 DA14585 补丁库。

把官方 SDK 解压成 `sdk6024/DA145xx_SDK/6.0.24.1464/`，其下应直接包含 `sdk/` 和 `third_party/`。在仓库根目录运行：

```powershell
$gcc = 'C:\path\to\arm-gnu-toolchain\bin'
py -3 -B fwB/build_tile_windows.py $gcc --peripheral --panel-controls --rect-demo --rgb-offline
py -3 -B fwB/repack_dual_boot.py
py -3 -B fwB/repack_dual_boot.py --app fwB/build-peripheral-rgb-win/esl.bin --output rebuilt-0x00000.img
```

`esl.bin` 是 SRAM 应用，不是完整 Flash 镜像。重打包工具使用随包正式镜像做模板，保留引导区、Product Header 和素材，替换两个应用槽并校验。只应传入上面命令生成的正常构建，不能使用 `--perf`、`--splash-fixture` 或 `--swd-flash` 的产物。无参数只校验发布镜像，无硬件操作。

- `peripheral/`：主固件、BLE 写屏与配置、双图启动；另含 SRAM 烧录助手及 WinRT 诊断。
- `src/`：板级引脚、ST7789 SPI/DMA、启动及串口日志。
- `config/`：DA14585 项目配置。
- `central/`：兼容的历史 Central 版和两版共用的图块接收代码。
- `Makefile*`：历史 GCC 工程与 Windows 构建脚本的源文件清单。历史 `make flash` / `pack_peripheral_image.py` CLI 依赖未随包提供的原参考镜像和构建产物；当前版请使用上述 `repack_dual_boot.py`。

参考：[烧录与验收](../release/esl-panel-dual-boot-20261129/README.md) · [版权及分发说明](../THIRD_PARTY_NOTICES.md)。
