# 整张 RGB565 照片 180° 切换实测

同一块副屏、Windows / Realtek、SRAM 调试版；WinRT 观察到 15 ms，ATT MTU 247，矩形窗口 1。取发布包 `figure1.rgb565`，每像素保留 RGB565 大端字节序，只反转像素位置生成 180° 图，不改 LCD 寄存器。不清屏：对每种编码从上到下写 40 个 320×6 横屏条带，原图画完后停 4 秒再发翻转图。整图耗时不含组包、建链或停留。

| 路径 | 分片 | 发出至末条确认 | 首至末条确认跨度 |
|---|---:|---:|---:|
| A2 原图 | 680 | 5.759 s | 5.640 s |
| A2 180° | 680 | 5.598 s | 5.460 s |
| A4 原图 | 505 | 4.751 s | 4.635 s |
| A4 180° | 504 | 4.807 s | 4.665 s |

条带确认是在写屏后返回，确认跨度是逐带更新持续时间的代理量，不是摄像测得的扫描撕裂。原图和翻转图完整在线顺序写入；本次未擦写外部 Flash。

```powershell
$panel = 'AA:BB:CC:DD:EE:FF'
py -3 -B docs/ble-ap/bench_flip.py --address $panel --id $panel --frame release/esl-panel-dual-boot-20261129/offline.rgb565 --throughput --hold 4
```
