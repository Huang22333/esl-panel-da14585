# A2 raw vs. A5 indexed4 BLE benchmark

Run in PowerShell from the repository root. Use a panel running firmware that advertises indexed4 on characteristic `0006`. Replace the BLE address and expected six-byte panel ID with those of your target; they can differ. The script checks the ID and the characteristic's feature value before sending pixels.

```powershell
py -3 -m pip install bleak
$address = 'AA:BB:CC:DD:EE:FF'
$panelId = 'AA:BB:CC:DD:EE:FF'
py -3 -B docs/ble-ap/bench_indexed4.py --address $address --id $panelId --count 20 --corrupt-crc
py -3 -B docs/ble-ap/bench_indexed4.py --address $address --id $panelId --count 20 --corrupt-crc --throughput
```

Use the second command for a separate Windows 11 ThroughputOptimized run. The preference is a request, not confirmation; the script reports actual connection interval and latency when the WinRT API makes them available, and keeps the request open until the benchmark finishes. This diagnostic uses Bleak's private WinRT device handle to avoid opening a second connection.

Each run sends both modes on the same connection, waiting for a matching notification before the next rectangle. Each pair uses identical native-order four-color pixels, with A2/A5 order reversed on alternating pairs. With `--corrupt-crc`, an A5 transfer with an intentionally incorrect CRC must receive rejection code `2` before sampling begins. Timings run from the first write to notification receipt, include peripheral work, and exclude setup, encoding, the negative check, and the inter-transfer pause. They are not radio airtime. The output includes median, nearest-rank p95, max, fragment count, and GATT value bytes (not ATT or link-layer overhead).

The default native size is `64 32`. At a usable GATT value length of 244 bytes, expect 4,096 payload bytes and 18 fragments for A2 versus 520 payload bytes and 3 fragments for A5. Use `--size WIDTH HEIGHT` and `--origin X Y` to change the native rectangle (240×320 display); since splitting is not used, `WIDTH × HEIGHT × 2` must be at most 4,096. Use `--value-length BYTES` to cap the value length below 244 for both modes; the script also respects the limit Bleak reports.

Run the offline tests without a BLE device or Bleak:

```powershell
py -3 -B -m unittest discover -s docs/ble-ap -p test_rect_indexed4.py -v
```
