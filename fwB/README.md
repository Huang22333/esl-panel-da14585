# DA14585 双图启动版固件构建

需要 Python 3.10+、ARM GNU GCC 12.2.1（xPack 或系统包均可），以及 Renesas SmartBond SDK `6.0.24.1464`。[Renesas SDK6 官方入口](https://lpccs-docs.renesas.com/Tutorial_SDK6/introduction.html)。不需要 Keil；链接时使用 SDK 自带的 DA14585 补丁库。

把官方 SDK 解压成 `sdk6024/DA145xx_SDK/6.0.24.1464/`，其下应直接包含 `sdk/` 和 `third_party/`。

## Linux / macOS / WSL（make）

```bash
cd fwB
make -j4                    # 默认 MODE=peripheral，产出 build-peripheral/esl.{elf,hex,bin}
make -j4 PANEL_CONTROLS=1 RECT_DEMO=1 RGB_OFFLINE=1   # 与发布版同配置
make -j4 MODE=central BUILD=build-central-tile         # 历史 Central 版
make -j4 MODE=benchmark BUILD=build-bench              # 无 BLE 的纯刷屏基准
```

`MODE=peripheral` 是默认目标，会拉入完整的 BLE SDK 源（清单见 `Makefile.ble`）与补丁库，产出**可用的价签固件**。可选开关：

| 开关 | 作用 |
|---|---|
| `PANEL_CONTROLS=1` | 背光与 RGB 指示灯控制 |
| `RECT_DEMO=1` | 在线矩形写屏 |
| `RGB_OFFLINE=1` | RGB565 离线底图 + 四位码授权（发布版用这个） |

⚠️ 不同模式必须用不同 `BUILD` 目录，Makefile 会拒绝交叉复用。

## Windows（构建脚本）

```powershell
$gcc = 'C:\path\to\arm-gnu-toolchain\bin'
py -3 -B fwB/build_tile_windows.py $gcc --peripheral --panel-controls --rect-demo --rgb-offline
py -3 -B fwB/repack_dual_boot.py
py -3 -B fwB/repack_dual_boot.py --app fwB/build-peripheral-rgb-win/esl.bin --output rebuilt-0x00000.img
```

两个入口的源清单、编译选项和链接参数一致，产物等价（同一工具链下逐字节相同）。

`esl.bin` 是 SRAM 应用，不是完整 Flash 镜像。重打包工具使用随包正式镜像做模板，保留引导区、Product Header 和素材，替换两个应用槽并校验。只应传入上面命令生成的正常构建，不能使用 `--perf`、`--splash-fixture` 或 `--swd-flash` 的产物。无参数只校验发布镜像，无硬件操作。

## 目录

- `peripheral/`：主固件、BLE 写屏与配置、双图启动；另含 SRAM 烧录助手及 WinRT 诊断。
- `src/`：板级引脚、ST7789 SPI/DMA、启动及串口日志。
- `config/`：DA14585 项目配置。
- `central/`：兼容的历史 Central 版和两版共用的图块接收代码。
- `Makefile.ble`：Central 与 Peripheral 共用的 SDK 源清单与补丁库路径。
- `pack_peripheral_image.py` / `verify_image.py`：历史 CLI，依赖未随包提供的 `ref/community_419.bin` 与 `build-central-tile/full.img`，**当前无法运行**；请用 `repack_dual_boot.py`。

## 开机页看门狗修复

`peripheral/peripheral.c` 的 `panel_start_boot_hold()` 在开机图停留期间每 250 ms 挂一个
`app_easy_timer` 唤醒 SDK 主循环。这样主循环得以按轮次执行 `wdg_reload()`，**不必在中断里
喂狗，也不关闭看门狗**。修复前的实现只在停留结束时挂一个定时器，广告尚未启动、又没有其他
IRQ 唤醒主循环，3000 ms 停留就会超过看门狗期限而反复复位。

`boot_ms + 9` 的偏移保留原实现语义（`MS_TO_TIMERUNITS` 向上取整的补偿）。若定时器创建失败，
`panel_start_boot_hold()` 返回 `false`，调用方立即 `panel_show_default()` 并继续启动流程，
不会卡在开机页。

## 已知差异

同一份源码在不同 GCC 版本下产物体积会不同（实测 12.2.1 编译出的 `esl.bin` 与随包发布版相差约 6 KiB，功能一致）。**不要用体积或校验和反推发布版是否由本仓库构建** —— 发布版镜像以 `release/` 内的文件为准，其 SHA-256 记录在仓库根 `SHA256SUMS.txt`。

参考：[烧录与验收](../release/esl-panel-dual-boot-20261129/README.md) · [版权及分发说明](../THIRD_PARTY_NOTICES.md)。
