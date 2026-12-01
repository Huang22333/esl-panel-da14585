# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
"""Build the DA14585 application with ARM GCC 12.2.1 (Windows or Linux)."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('gcc_bin', type=Path, help='ARM GNU toolchain bin directory')
    parser.add_argument('--sdk', type=Path, help='override SDK 6.0.24.1464 directory')
    parser.add_argument('--output-dir', type=Path, help='override application output directory')
    parser.add_argument('--interval-ms', type=int, choices=(15, 30), default=30)
    parser.add_argument('--peripheral', action='store_true')
    parser.add_argument('--flash-survey', action='store_true', help='read-only sweep of upper Flash on boot')
    parser.add_argument('--provision-key', help='enable test-only asset writes with a 64-bit hex key')
    parser.add_argument('--panel-controls', action='store_true', help='build Peripheral with LCD and light controls')
    parser.add_argument('--rect-demo', action='store_true', help='build SRAM rectangle prototype')
    parser.add_argument('--rgb-offline', action='store_true', help='build RGB565 offline image and four-digit provisioning')
    parser.add_argument('--perf', action='store_true', help='instrument rectangles in a separate SRAM-only build')
    parser.add_argument('--splash-fixture', action='store_true', help='simulate a 16-color slot in an SRAM-only performance build')
    parser.add_argument('--swd-flash', action='store_true', help='build isolated SRAM-only SWD flash helper')
    args = parser.parse_args()
    if args.swd_flash and (not args.peripheral or args.panel_controls or args.provision_key or args.flash_survey):
        parser.error('--swd-flash requires plain --peripheral')
    if args.splash_fixture and not (args.rgb_offline and args.perf):
        parser.error('--splash-fixture requires --rgb-offline --perf')
    if args.perf and (not args.peripheral or not args.rect_demo):
        parser.error('--perf requires --peripheral --panel-controls --rect-demo')
    if args.rgb_offline and not args.rect_demo:
        parser.error('--rgb-offline requires --rect-demo')
    if args.rect_demo and not args.panel_controls:
        parser.error('--rect-demo requires --panel-controls')
    if args.panel_controls and (not args.peripheral or args.provision_key or args.flash_survey):
        parser.error('--panel-controls requires a normal --peripheral build')
    if (args.flash_survey or args.provision_key) and not args.peripheral:
        parser.error('Flash options require --peripheral')
    if args.provision_key and not re.fullmatch('[0-9a-fA-F]{16}', args.provision_key):
        parser.error('--provision-key requires exactly 16 hex digits')
    gcc_bin = args.gcc_bin.resolve(strict=True)
    sdk_override = args.sdk.resolve(strict=True).as_posix() if args.sdk else None
    output_override = args.output_dir.resolve() if args.output_dir else None
    os.chdir(Path(__file__).resolve().parent)
    out = Path('build-peripheral-rgb-win' if args.rgb_offline else
               'build-peripheral-rect-win' if args.rect_demo else
               'build-peripheral-controls-win' if args.panel_controls else
               'build-peripheral-provision-win' if args.provision_key else
               'build-peripheral-survey-win' if args.flash_survey else
               'build-peripheral-win' if args.peripheral else 'build-central-tile-win')
    if args.perf:
        out = Path(str(out) + '-perf')
    if args.swd_flash:
        out = Path('build-swd-flash-win')
    out = output_override or out
    out.mkdir(parents=True, exist_ok=True)
    sdk = sdk_override or '../sdk6024/DA145xx_SDK/6.0.24.1464'
    exe = '.exe' if os.name == 'nt' else ''
    common = sdk + '/sdk/common_project_files'
    make = Path('Makefile').read_text(encoding='utf8')
    central = Path('Makefile.central').read_text(encoding='utf8')

    def run(tool, *args, quiet=False):
        result = subprocess.run([str(gcc_bin / f'arm-none-eabi-{tool}{exe}'), *map(str, args)],
                                capture_output=quiet)
        if result.returncode and quiet:
            print(result.stderr.decode(errors='replace'), flush=True)
        result.check_returncode()

    def paths(text, var, ext):
        return [s.replace('$(SDK)', sdk) for s in re.findall(
            rf'^{var}\s*\+?=\s*(\$\(SDK\)/\S+\.{ext})', text, re.M)]

    sources = paths(make, 'SDK_SRC', 'c')
    # BLE SDK 源清单在 Makefile.ble（Central 与 Peripheral 共用），
    # 回退到 Makefile.central 以兼容重构前的旧布局。
    ble = Path('Makefile.ble')
    manifest = ble.read_text(encoding='utf8') if ble.exists() else central
    sources = paths(make, 'SDK_SRC', 'c')
    extra = re.search(r'\$\(addprefix \$\(SDK\)/sdk/,\s*\\(.*?)\)', manifest, re.S)[1]
    sources += [sdk + '/sdk/' + s for s in extra.replace('\\', '').split()]
    sources += paths(manifest, 'SDK_SRC', 'c')
    sources += ['src/' + s + '.c' for s in ('board', 'st7789', 'exceptions', 'crt0', 'arch_asm_gcc', 'console')]
    sources += ['peripheral/peripheral.c' if args.peripheral else 'central/central.c', 'central/tile_rx.c']
    sources += paths(make, 'ASM_SRC', 'S')
    sources += [sdk + '/sdk/platform/driver/uart/uart_utils.c']
    if len(sources) != 42 or len({Path(s).stem for s in sources}) != len(sources):
        raise ValueError('Source manifest changed; reconcile with Makefile and Makefile.central')

    arch = '-mcpu=cortex-m0 -mthumb -mfloat-abi=soft'.split()
    defs = ['-D__DA14585__', '-DESL_BLE_CENTRAL=1', '-DESL_BLE_TILE=1',
            f'-DESL_CONN_INTERVAL_MS={args.interval_ms}']
    if args.peripheral:
        defs = ['-D__DA14585__', '-DESL_BLE_PERIPHERAL=1']
        if args.rect_demo:
            defs.append('-DESL_RECT_DEMO=1')
        if args.perf:
            defs.append('-DESL_PANEL_PERF=1')
        if args.rgb_offline:
            defs.append('-DESL_RGB_OFFLINE=1')
        if args.splash_fixture:
            defs.append('-DESL_SPLASH_FIXTURE=1')
        if args.swd_flash:
            defs.append('-DESL_SWD_FLASH=1')
        if args.panel_controls:
            defs.append('-DESL_PANEL_CONTROLS=1')
        if args.flash_survey:
            defs.append('-DESL_FLASH_SURVEY=1')
        if args.provision_key:
            defs.append(f'-DESL_PROVISION_KEY=0x{args.provision_key}ULL')
    platform = sdk + '/sdk/platform/include'
    inc = ['-I' + p for p in ('peripheral' if args.peripheral else 'central', 'central', 'config', 'src', sdk + '/third_party/rand',
           *[sdk + '/' + p for p in Path('../docs/reference/inc_paths.txt').read_text().split()])]
    script = out / 'ldscript.lds'
    run('gcc', *arch, *defs, '-E', '-P', '-Iconfig', '-I'+platform,
        '-I'+platform+'/CMSIS/5.9.0/CMSIS/Core/Include', '-I'+common,
        '-I'+common+'/ldscripts', '-I'+common+'/misc',
        common+'/ldscripts/ldscript_DA14585_586.lds.S', '-o', script)
    source = script.read_text()
    target = 'LONG (__data_end__ - __data_start__)'
    if source.count(target) != 1:
        raise ValueError('Unexpected SDK copy table')
    script.write_text(source.replace(target, 'LONG ((__data_end__ - __data_start__) / 4)'))

    def compile_source(src):
        obj = out / (Path(src).stem + '.o')
        if src.endswith('.S'):
            opts = '-g -x assembler-with-cpp'.split()
        else:
            opts = ('-include da1458x_config_basic.h -include da1458x_config_advanced.h '
                    '-include user_config.h -Os -g -ffunction-sections -fdata-sections '
                    '-fno-common -std=gnu99 -Wall -Wno-unused-variable -Wno-unused-but-set-variable').split()
        if src.endswith('/uart_utils.c'):
            opts += ['-include', 'src/itoa_fix.h']
        run('gcc', *arch, *defs, *inc, *opts, '-c', src, '-o', obj, quiet=True)
        return obj

    with ThreadPoolExecutor(6) as pool:
        objects = list(pool.map(compile_source, sources))
    elf = out / 'esl.elf'
    run('gcc', *objects, sdk+'/sdk/platform/system_library/output/Keil_5/da14585_586.lib',
        *arch, '-T', script, '-Wl,-L'+common+'/misc', '-Wl,--gc-sections',
        '-Wl,-Map='+out.as_posix()+'/esl.map', '-Wl,--print-memory-usage',
        '-nostartfiles', '-Wl,-eReset_Handler', '-specs=nano.specs', '-specs=nosys.specs',
        '-u', '_printf_float', '-o', elf)
    run('objcopy', '-O', 'binary', elf, out/'esl.bin')
    run('objcopy', '-O', 'ihex', elf, out/'esl.hex')
    run('size', elf)


if __name__ == '__main__':
    main()
