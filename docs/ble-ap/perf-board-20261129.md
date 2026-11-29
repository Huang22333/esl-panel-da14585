# DA14585 副屏实测：Windows 连接间隔与矩形写屏

平台：同一块 DA14585/ST7789 副屏、同一台 Windows 11（build 26200）及内置 Realtek，COM5 115200，J-Link SWD。先测板上原来运行的版本，再将独立的 RGB565 性能固件加载到 SRAM；没有擦写外部 Flash。固件只在连接结束后输出矩形统计，不逐包打印。

## 测试结果

| 四卡 1 Hz（每轮 4 个矩形，窗口 1） | 底图 | 中位 | P95 | 最长 | 超过 1 s |
|---|---:|---:|---:|---:|---:|
| 原运行固件，默认 Windows，20 轮 | 8.597 s | 492.8 ms | 636.5 ms | 784.4 ms | 0 |
| SRAM 性能版，默认 Windows，20 轮 | 9.207 s | 518.3 ms | 717.9 ms | 746.8 ms | 0 |
| SRAM 性能版，Windows ThroughputOptimized，20 轮 | 5.730 s | 324.3 ms | 368.6 ms | 373.3 ms | 0 |
| SRAM 性能版，Windows ThroughputOptimized，60 轮复测 | 5.672 s | 324.4 ms | 361.6 ms | 389.8 ms | 0 |

60 轮复测收齐了 240 个四卡完成通知（不含底图的 40 个），仍观察到 15 ms。它验证了短测可复现，但不是 30 分钟稳定性认证。

同一份 SRAM 固件对照：WinRT 记录默认档从 15 ms 变为 60 ms，高吞吐档则观察到 15 ms。ATT MTU 247，默认档在固件端确认 DLE RX/TX 都是 251 octets。20 轮样本 P95 只用于本机对照，不代表其他 Windows 设备或长时间稳定性。

同一次 BLE 连接，默认档、窗口 1、相同样图；每条路径均 40 个矩形。计时不含配图/建链/最初清屏：

| 路径 | 分片数 | 发送到末次确认 |
|---|---:|---:|
| A3：收包、CRC 和确认，不写 LCD | 680 | 10.445 s |
| A2：RGB565 收包、CRC、写屏和确认 | 680 | 11.100 s |
| A4：无损 LZ4 或原始回退、CRC、写屏和确认 | 505 | 10.660 s |

串口合计：1,865 片、433,515 字节 GATT value、120 个矩形成功、0 拒绝；最后连接间隔 60 ms、latency 0。120 个矩形合计校验阶段 3.760 s（包括 LZ4 解压与调度/中断影响；未分拆成纯 CRC），LCD 路径 0.577 s（包含窗口设置、DMA 及等待；A3 的跳过路径只有测量开销），单矩形 LCD 最长 7.396 ms。计时使用 16 MHz SysTick，RGB PWM 正使用 SysTick 时只统计包数，不测阶段用时。减少包数有收益，但本轮仍受等矩形完成和处理时间影响，不能把 GATT API 耗时当作空口耗时。

## 复现

在根目录运行（替换 GCC 路径、串口与板 ID）：

```powershell
py -3 -B fwB/build_tile_windows.py C:\path\to\gcc\bin --peripheral --panel-controls --rect-demo --rgb-offline --perf
powershell.exe -NoProfile -File fwB/peripheral/load_ram.ps1 -Build rgb-perf -Port COM5 -ListenSeconds 120
```

从另一终端运行以下命令；两次之间等待上一连接关闭：

```powershell
$panel = 'AA:BB:CC:DD:EE:FF'
$frame = 'release/esl-panel-dual-boot-20261129/offline.rgb565'
py -3 -B fwB/peripheral/bench_winrt.py default --address $panel --id $panel --frame $frame --dashboard --samples 20
py -3 -B fwB/peripheral/bench_winrt.py throughput --address $panel --id $panel --frame $frame --dashboard --samples 20
py -3 -B fwB/peripheral/bench_winrt.py default --address $panel --id $panel --frame $frame --diagnose --compress
```

`bench_winrt.py` 是诊断脚本，使用 Bleak WinRT 私有 `_requester`，不作为正式 GUI 接口。高吞吐偏好只在脚本持有请求对象时生效，结束时主动关闭请求。默认构建不含计数器；不要把 `--perf` 生成的 SRAM 镜像交给 Flash 工具烧录。板子断电重上恢复运行 Flash 中的原固件。

下一步：上位机把高吞吐偏好做成 Windows 11 可选项，并记录实际参数；继续保留窗口 1。UI 再做控件级差分。固件若还要缩短大图处理时间，单独测 CRC 和解压；在板上 A/B 比对 16 项 nibble CRC32 查表，核对线上 CRC 兼容性、链接空间和照片端到端用时。
