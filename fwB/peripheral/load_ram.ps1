# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Huang22333
param([string]$Port='COM5',[int]$ListenSeconds=12,[string]$JLink='C:\Program Files (x86)\SEGGER\JLink_V632i\JLink.exe',
      [ValidateSet('normal','provision','survey','controls','rect','rgb','rect-perf','rgb-perf')] [string]$Build='normal')
$ErrorActionPreference='Stop'
$folders=@{'rgb-perf'='build-peripheral-rgb-win-perf';'rect-perf'='build-peripheral-rect-win-perf';rgb='build-peripheral-rgb-win';rect='build-peripheral-rect-win';normal='build-peripheral-win';controls='build-peripheral-controls-win';provision='build-peripheral-provision-win';survey='build-peripheral-survey-win'}
$bin=(Resolve-Path (Join-Path $PSScriptRoot "../$($folders[$Build])/esl.bin")).Path
$b=Join-Path ([IO.Path]::GetTempPath()) ('esl-'+[guid]::NewGuid()+'.bin')
Copy-Item -LiteralPath $bin -Destination $b
$p=[IO.Ports.SerialPort]::new($Port,115200,'None',8,'One')
try {
    $p.Open()
    $argsJ=@('-Device','Cortex-M0','-If','SWD','-Speed','1000','-AutoConnect','0','-ExitOnError','1')
    $log=@('connect','mem16 0x50000012 1','exit') | & $JLink @argsJ
    $reg=[regex]::Match(($log -join "`n"),'50000012 = ([0-9A-Fa-f]{4})')
    if($LASTEXITCODE -or !$reg.Success){$log; throw 'Cannot read SYS_CTRL_REG'}
    $v=([Convert]::ToInt32($reg.Groups[1].Value,16) -band 0x7ffc) -bor 0x8002
    @('connect','h',('loadbin "{0}", 0x07FC0000' -f $b),'mem32 0x07FC0000 2',('w2 0x50000012 0x{0:X4}' -f $v),'exit') | & $JLink @argsJ
    if($LASTEXITCODE){throw 'J-Link RAM load failed'}
    $clock=[Diagnostics.Stopwatch]::StartNew()
    while($clock.Elapsed.TotalSeconds -lt $ListenSeconds){$x=$p.ReadExisting(); if($x){[Console]::Write($x)}; Start-Sleep -Milliseconds 60}
} finally {$p.Dispose(); if((Resolve-Path -LiteralPath $b).Path -eq $b){Remove-Item -LiteralPath $b}}
