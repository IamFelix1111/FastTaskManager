@echo off
rem SPDX-FileCopyrightText: 2026 IamFelix1111
rem SPDX-License-Identifier: LGPL-3.0-or-later
rem FastTaskManager checks inside the shared Windows Sandbox.
rem Submit from the host:  tools\sandbox\submit.sh
rem The script must stay pure ASCII: cmd reads it in the system code page.
setlocal
set APP=C:\Tools\out\guest\fasttaskmanager\FastTaskManager.exe
set GUEST=C:\Tools\out\guest\fasttaskmanager
set OUT=C:\Tools\out\sandbox\ftm-selftest

echo [environment]
ver
whoami
net session >nul 2>&1 && (echo elevated=yes) || (echo elevated=no)

echo [selftest, elevated]
rem --exit-after is a safety net: the self-test closes the window by itself after about 13 s.
"%APP%" --selftest "%OUT%" --trace "%OUT%\trace-selftest.txt" --exit-after 90000
echo [selftest exit %errorlevel%]
if exist "%OUT%\result.txt" type "%OUT%\result.txt"

echo [selftest, standard user token]
mkdir "%OUT%\std" >nul 2>&1
del "%OUT%\std\result.txt" >nul 2>&1
runas /trustlevel:0x20000 "%APP% --selftest %OUT%\std --trace %OUT%\std\trace-std.txt --exit-after 90000"
rem runas does not wait: poll for the result instead (up to 40 s)
powershell -NoProfile -Command "for($i=0;$i -lt 80 -and -not (Test-Path '%OUT%\std\result.txt');$i++){Start-Sleep -Milliseconds 500}"
if exist "%OUT%\std\result.txt" (type "%OUT%\std\result.txt") else (echo PROBLEM: no result from the standard-user run)

echo [soak: 20 s on the Performance tab]
"%APP%" --tab 1 --exit-after 20000 --trace "%OUT%\trace-soak.txt"
findstr /c:"WM_DESTROY" /c:"failed" "%OUT%\trace-soak.txt"

echo [lifecycle: single instance, settings saved and restored]
powershell -NoProfile -ExecutionPolicy Bypass -File "%GUEST%\lifecycle.ps1" -App "%APP%" -Out "%OUT%"

echo [start-up time, one normal launch per tab]
powershell -NoProfile -ExecutionPolicy Bypass -File "%GUEST%\launch-time.ps1" -App "%APP%" -Out "%OUT%"

taskkill /f /im FastTaskManager.exe >nul 2>&1
taskkill /f /im notepad.exe >nul 2>&1
echo [leftover processes]
tasklist /fi "imagename eq FastTaskManager.exe" | find /i "FastTaskManager"
tasklist /fi "imagename eq notepad.exe" | find /i "notepad"
echo [done]
exit /b 0
