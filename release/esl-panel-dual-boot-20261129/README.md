# 双图启动版烧录与验收

仅适用于 HX-ET0240BNID-B-V1.0（DA14585 + ST7789 + 512 KiB SPI Flash，JEDEC `A1 40 13`）。先在一台相同板上试刷。下列地址是外部 SPI Flash 偏移，不是 CPU 地址。

| 文件 | 写入地址 | 擦除范围（含端点） |
|---|---:|---:|
| [一体镜像](complete-0x00000.img) | `0x00000` | `0x00000–0x73FFF` |
| [固件（含默认介绍图）](firmware-0x00000.img) | `0x00000` | `0x00000–0x38FFF` |
| [RGB565 底图分区](offline-rgb565-0x40000.img) | `0x40000` | `0x40000–0x65FFF` |
| [独立介绍图分区](boot-intro-0x6A000.img) | `0x6A000` | `0x6A000–0x73FFF` |

优先用 SWD 写一体镜像；它会覆盖上述范围内的旧业务数据及空隙，但保留 `0x74000–0x7FFFF`，包括开机配置。分区写可保留间隙或旧图。不要整片擦除，不要把高地址图槽改写到低地址。

## J-Link SWD（实板验证路径）

J3 丝印为 VBAT/DIO/CLK/GND。DIO 接 SWDIO、CLK 接 SWCLK、GND 共地，J-Link VTref 接板的参考电压；板按原规格供电，勿把 VTref 当供电输出。需要 Windows、J-Link Commander 及[构建依赖](../../fwB/README.md)。从仓库根目录运行，替换工具路径：

```powershell
$gcc = 'C:\path\to\arm-gnu-toolchain\bin'
$jlink = 'C:\path\to\JLink.exe'
py -3 -B fwB/build_tile_windows.py $gcc --peripheral --swd-flash
# 不传 --image：只备份 512 KiB，不写 Flash。
py -3 -B fwB/peripheral/swd_flash_host.py $gcc --jlink $jlink --backup before-flash-read.bin
# 确认备份和板型后，写入并用另一个未存在的文件名保存烧前备份。
py -3 -B fwB/peripheral/swd_flash_host.py $gcc --jlink $jlink --backup before-flash-write.bin --image release/esl-panel-dual-boot-20261129/complete-0x00000.img
```

只有确认为全空的新芯片才加 `--allow-blank`。脚本检查 JEDEC、写入后逐块回读并最终比较整片内容，不支持用 `--image` 写入分区镜像。本版一体镜像已在同款板通过 SWD 写入、读回及复位启动日志验证。

### 已装双图启动版：只更新应用槽（推荐）

同样先构建 SRAM 助手，然后执行以下命令；`--backup` 必须是不重名路径。程序检查已有引导和 Product Header，与本版不一致时拒绝写入；只擦写有变化的应用扇区，并对整片做最终比较。旧图、配置以及引导不变。不可对全空板使用 `--firmware`。

```powershell
py -3 -B fwB/peripheral/swd_flash_host.py $gcc --jlink $jlink --backup before-flash-hotfix.bin --firmware release/esl-panel-dual-boot-20261129/firmware-0x00000.img
```

## SST 或其他 SPI 编程工具

仅在工具已确认能访问完整 512 KiB 时使用。SST 选 **DA14585 → SPI Flash Programmer → Do not modify**（不是 Bootable），按表擦写并 Verify。实测当前 SST 无法访问 `0x40000`，遇到同样问题请改用 SWD，不要重试到低地址。只刷固件分区时，也可以用 [BLE 接口](../../docs/ble-ap/接口参考.md)授权上传[原始 RGB565](offline.rgb565)；独立介绍图不能经当前 BLE 写入。

## 验收

断电重启，预期先显示介绍图，再切换至离线底图并广播 `ESL-Panel`。停留时间为 0 时会跳过介绍；有效的独立介绍图优先于固件默认图。UART2 仅用于日志：115200 8N1，CH340 RXD→J1 UTX 并共地，**不接 CH340 TXD→URX**（P0_5 与 Flash MISO 共用）。

[介绍图预览](boot-preview.png) · [底图预览](offline-preview.png) · [全包校验值](../../SHA256SUMS.txt)。
