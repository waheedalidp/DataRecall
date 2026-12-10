@echo off
setlocal
where powershell.exe >nul 2>&1
if errorlevel 1 (
    echo Windows PowerShell 5.1 is required to run the launcher.
    exit /b 1
)
powershell.exe -NoProfile -File "%~dp0Start-DataRecall.ps1" %*
exit /b %errorlevel%
