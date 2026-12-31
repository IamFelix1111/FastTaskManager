# SPDX-FileCopyrightText: 2026 IamFelix1111
# SPDX-License-Identifier: LGPL-3.0-or-later
# Lifecycle checks for FastTaskManager inside the sandbox: single instance, closing through the
# window (which saves the settings), restoring them on the next start.  ASCII only.
param([string]$App, [string]$Out)
$ErrorActionPreference = 'Continue'
$lines = @()

function Wait-Window($p) {
    $deadline = (Get-Date).AddSeconds(15)
    while (-not $p.HasExited -and $p.MainWindowHandle -eq 0 -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 50; $p.Refresh() }
}

# 1. a second start must bring the first window forward and leave again
$first = Start-Process -FilePath $App -ArgumentList '--tab','1','--exit-after','30000','--trace',"$Out\trace-first.txt" -PassThru
Wait-Window $first
$second = Start-Process -FilePath $App -ArgumentList '--trace',"$Out\trace-second.txt" -PassThru
$left = $second.WaitForExit(10000)
$lines += "second instance left by itself: $left, exit code $($second.ExitCode); first still running: $(-not $first.HasExited)"

# 2. closing through the window saves the settings
$closed = $first.CloseMainWindow()
$gone = $first.WaitForExit(10000)
$lines += "CloseMainWindow returned $closed, exited: $gone, exit code $($first.ExitCode)"

# 3. the next start restores them (trace line 'settings loaded')
$third = Start-Process -FilePath $App -ArgumentList '--trace',"$Out\trace-third.txt",'--exit-after','3000' -PassThru
$third.WaitForExit(15000) | Out-Null
if (Test-Path "$Out\trace-third.txt") {
    $lines += Get-Content "$Out\trace-third.txt" | Where-Object { $_ -match 'settings loaded|WM_DESTROY' } | ForEach-Object { "third start: $($_.Trim())" }
} else { $lines += "third start: no trace written" }

# 4. a saved "Always on top" is applied at start-up (trace line 'start always-on-top=...')
New-Item -Path 'HKCU:\Software\FastTaskManager' -Force | Out-Null
New-ItemProperty -Path 'HKCU:\Software\FastTaskManager' -Name AlwaysOnTop -Value 1 -PropertyType DWord -Force | Out-Null
$fourth = Start-Process -FilePath $App -ArgumentList '--trace',"$Out\trace-top.txt",'--exit-after','5000' -PassThru
$fourth.WaitForExit(15000) | Out-Null
if (Test-Path "$Out\trace-top.txt") {
    $lines += Get-Content "$Out\trace-top.txt" | Where-Object { $_ -match 'start always-on-top|window shown' } | ForEach-Object { "topmost run: $($_.Trim())" }
} else { $lines += "topmost run: no trace written" }

Remove-Item -Path 'HKCU:\Software\FastTaskManager' -Recurse -ErrorAction SilentlyContinue
$lines | ForEach-Object { "log: $_" }
