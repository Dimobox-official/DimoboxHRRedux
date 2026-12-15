@echo off
setlocal
cd /d "%~dp0"
set "JS="
if exist "%~dp0node.exe" set "JS=%~dp0node.exe"
if not defined JS for /f "delims=" %%i in ('where node.exe 2^>nul') do if not defined JS set "JS=%%i"
if not defined JS if exist "%LOCALAPPDATA%\qwen-code\qwen-code\node\node.exe" set "JS=%LOCALAPPDATA%\qwen-code\qwen-code\node\node.exe"
if not defined JS (
 echo Node.js 22+ is required for Studio and AI. Opening the offline editor.
 start "" "%~dp0Editor.html"
 exit /b 0
)
if not exist Editor.html (
 echo Build Editor.html first with npm ci and npm run build
 pause
 exit /b 1
)
if "%~1"=="--terminal" (
 "%JS%" studio.mjs
 exit /b
)
set "MODE=--editor"
if "%~1"=="--ai" set "MODE=--ai"
if "%~1"=="--code" set "MODE=--code"
powershell.exe -NoProfile -Command "Start-Process -FilePath $env:JS -ArgumentList @('studio.mjs',$env:MODE,'--gui') -WorkingDirectory (Get-Location).Path -WindowStyle Hidden"
