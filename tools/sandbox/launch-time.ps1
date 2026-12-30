# SPDX-FileCopyrightText: 2026 IamFelix1111
# SPDX-License-Identifier: LGPL-3.0-or-later
param([string]$App, [string]$Out)
# Runs inside Windows Sandbox (called by selftest.cmd).  For every tab it starts the program the
# normal way, measures how long the window takes to appear and checks that it closes by itself.
# Must stay pure ASCII.

foreach ($tab in 0..3) {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $startInfo = New-Object Diagnostics.ProcessStartInfo -Property @{
        FileName = $App
        Arguments = "--tab $tab --exit-after 3000 --trace `"$Out\trace-tab$tab.txt`""
        WorkingDirectory = (Split-Path $App)
    }
    $process = [Diagnostics.Process]::Start($startInfo)
    $visible = $false
    while ($watch.ElapsedMilliseconds -lt 15000) {
        $process.Refresh()
        if ($process.MainWindowHandle -ne [IntPtr]::Zero) { $visible = $true; break }
        Start-Sleep -Milliseconds 5
    }
    $watch.Stop()
    if ($visible) { "log: tab $tab window appeared after $($watch.ElapsedMilliseconds) ms (Process.Start and 5 ms polling included)" }
    else { "PROBLEM: tab $tab no window within 15 s" }

    if (-not $process.WaitForExit(12000)) { "PROBLEM: tab $tab did not exit by itself"; $process.Kill() }
    elseif ($process.ExitCode -eq 0) { "log: tab $tab exit code 0" }
    else { "PROBLEM: tab $tab exit code $($process.ExitCode)" }
}
