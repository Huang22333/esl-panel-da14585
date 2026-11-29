# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Debug only: run the release benchmark with optional WinRT throughput preference.

Pass panel_image_demo.py arguments after the mode. Requires Windows 11 and
Bleak's WinRT backend; accesses its private _requester to avoid a second GATT session.
"""
import runpy
import sys
from pathlib import Path

import bleak
from winrt.windows.devices.bluetooth import BluetoothLEPreferredConnectionParameters


class ProbeClient(bleak.BleakClient):
    async def __aenter__(self):
        await super().__aenter__()
        try:
            device = self._backend._requester
            self.preference = None

            def report(sender, _):
                p = sender.get_connection_parameters()
                print(f'WinRT actual: interval={p.connection_interval * 1.25:g} ms, '
                      f'latency={p.connection_latency}', flush=True)

            self.param_token = device.add_connection_parameters_changed(report)
            report(device, None)
            if mode == 'throughput':
                p = BluetoothLEPreferredConnectionParameters.throughput_optimized
                self.preference = device.request_preferred_connection_parameters(p)
                print(f'WinRT requested throughput: {p.min_connection_interval * 1.25:g}-'
                      f'{p.max_connection_interval * 1.25:g} ms', flush=True)
            return self
        except BaseException:
            await self.__aexit__(*sys.exc_info())
            raise

    async def __aexit__(self, *exc):
        try:
            device = self._backend._requester
            if device is not None and hasattr(self, 'param_token'):
                device.remove_connection_parameters_changed(self.param_token)
            if getattr(self, 'preference', None) is not None:
                self.preference.close()
        finally:
            await super().__aexit__(*exc)


if __name__ == '__main__':
    if len(sys.argv) < 2 or sys.argv[1] not in ('default', 'throughput'):
        raise SystemExit('Usage: bench_winrt.py {default|throughput} <panel_image_demo arguments>')
    mode = sys.argv.pop(1)
    root = Path(__file__).resolve().parents[2]
    host = root / 'release' / 'esl-panel-20261129' / 'host'
    sys.path.insert(0, str(host))
    bleak.BleakClient = ProbeClient
    runpy.run_path(str(host / 'panel_image_demo.py'), run_name='__main__')
