@echo off
setlocal
powershell.exe -NoProfile -File "%~dp0play.ps1" -Renderer native -GraphicsFile "%~dp0native\gpu.psd1" -Fps60 %*
if errorlevel 1 (
    echo Check the error above. Run build-player.ps1 first if the game has not been built.
    if "%~1"=="" pause
    exit /b 1
)
