# RGB565 版：16 色开机图与快速底图

启动流程：配置时长非零且有校验通过的 ELI1 图时，优先尝试 0x6A000 的独立图槽，其次是 0x2E000 的随固件默认图。先画完开机图、开始计时，在停留期间验证 RGB565 底图；验证和停留均结束后再切换。无有效开机图或时长为 0 时直接进入底图；底图无效时仍显示测试图。RGB565 版不再画标题或板 ID 开机页，BLE 读状态仍可查板 ID，授权码画面保留。旧 22 字节配置记录与写入格式不变，标题字段仍兼容接受但不显示。

硬件 SPI 在 Flash 和 LCD 引脚之间同步切换；现有图像格式、坐标映射、外置 Flash 分区不变。两种图使用 6 行一块，复用在线矩形缓冲、转成原生 LCD 数据顺序后再写显示控制器，LCD 窗口次数由 RGB565 的 240 降为 40。16 色 ESR1/ELI1 双 CRC 在一次 Flash 扫描中完成；RGB565 同样保留完整性校验，CRC 使用增量查表。GRAM 仍是单页，快速条带写入不是原子翻页。

## SRAM 实测

同一块板，J-Link RAM 加载，串口 COM5。现有 RGB565 图为 0x40100；实际独立开机槽 0x6A000 首部为空，双图顺序用 `--splash-fixture` 测：读取照常执行硬件 SPI，但返回的独立开机槽内容由调试固件替换成 16 色条带。没有写入任何 Flash，也没有用相机或 GRAM 读回验证像素。

| 阶段 | 旧 RGB565 | 新 RGB565 | 16 色模拟开机图 |
|---|---:|---:|---:|
| 校验读 + CRC | 4.27 s | 0.76 s | 未单独计时 |
| 显示读 Flash | 3.04 s | 0.47 s | 0.15 s（含模拟数据替换） |
| 数据重排 / 展开 | 逐行路径未单列 | 0.15 s | 0.22 s |
| LCD 设置窗口 + 写像素 | 0.35 s | 0.29 s | 0.29 s |
| 开始画到画完 | 3.39 s | 0.91 s | 0.66 s |

不含引导、屏幕初始化、开机图校验及配置停留。无模拟数据的 SRAM 版也已复测现有 RGB565 底图和 A2/A5 在线写屏，坏 CRC 正常拒绝。测试结束后板上运行无模拟数据的 SRAM 版；断电恢复原 Flash 固件。

## 构建

```powershell
py -3 -B fwB/build_tile_windows.py C:\path\to\gcc\bin --peripheral --panel-controls --rect-demo --rgb-offline --perf
powershell.exe -NoProfile -File fwB/peripheral/load_ram.ps1 -Build rgb-perf -ListenSeconds 10
```

空开机槽下可在构建参数另加 `--splash-fixture` 验证流程；它只允许用于 `--perf`，请勿把调试版烧入 Flash。重建不含该参数的镜像可退出模拟模式。

正式 Flash 包的重建及烧录请参阅[当前构建说明](../../fwB/README.md)。
