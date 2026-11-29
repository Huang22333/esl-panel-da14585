# 多编码仪表盘 Demo

320×240 横屏。静态底图按条带以 A4 LZ4 上传一次。CPU/GPU/RAM/NET 均为模拟值，每轮只画四个控件的动态矩形，不重传底图。CPU 优先，使用 A5 36×24 四色单包；GPU 用 A0 双色；RAM 用 A2 原始 RGB565 渐变；NET 用 A4 无损 LZ4。各矩形收齐 CRC 校验后写屏，等待完成通知才发送下一个，不做四卡原子提交。

![上位机渲染预览，不是实屏照片](mixed-dashboard-preview.png)

## 实板对照

Windows 11 / Realtek / DA14585 SRAM 调试固件，实际连接间隔 15 ms，ATT MTU 247，矩形窗口 1。对照模式在同一条连接交替先后顺序，分别以混合编码与全 A2 发送同样的四块画面；两者的计时都包含一份渲染开销。首次底图不计入每轮耗时。

| 方案 | 轮数 | 整轮中位 | P95 | 最慢 | 每轮 GATT 分片 |
|---|---:|---:|---:|---:|---:|
| 四块全 A2 对照 | 30 | 474.2 ms | 525.8 ms | 556.4 ms | 55 |
| 混合编码对照 | 30 | 247.5 ms | 300.8 ms | 302.4 ms | 20 |
| 仅混合编码，1 Hz | 60 | 257.8 ms | 295.5 ms | 301.9 ms | 20 |
| 仅混合编码，约 3 Hz | 60 | 244.5 ms | 276.5 ms | 300.9 ms | 20 |

3 Hz 短测在约 333 ms 截止下 60 轮均完成，不作为长期稳定性或最大刷新率结论。

1 Hz 连续测试 60 轮收到 240 个控件完成确认，未错过期限。混合对照累计 GATT value 137,660 B，比全 A2 的 386,970 B 少约 64%。CPU A5 在 1 Hz 测试中的单项 P95 为 46.7 ms，RAM A2 单项中位 134.7 ms，仍占整轮约一半。静态底图 40 个 LZ4 矩形、52 个分片、7115 B GATT value，用时约 1.9 s；这个数字是高度可压缩的仪表盘底图，不能外推到照片。

## 复现

板端需要已加载 A5 的 SRAM 调试固件；见[四色协议和加载步骤](indexed4.md)。脚本只接收指定地址和板 ID，不擦写 Flash，不依赖 Pillow。

```powershell
$panel = 'AA:BB:CC:DD:EE:FF'
py -3 -B docs/ble-ap/mixed_dashboard.py --address $panel --id $panel --samples 60 --throughput
py -3 -B docs/ble-ap/mixed_dashboard.py --address $panel --id $panel --samples 30 --compare --throughput
py -3 -B -m unittest discover -s docs/ble-ap -p test_mixed_dashboard.py -v
```

`--period` 可调实际更新间隔，界面页脚 1 Hz 为默认演示标识。逾期跳过追赶式发送，不堆积旧轮。计时以写屏完成通知为准，不是光学测量，也不代表整个画面在同一瞬间更新。
