@echo off
setlocal
cd /d "%~dp0..\.." || exit /b 1
if not defined UCRT64_DIR set "UCRT64_DIR=C:\msys64\ucrt64"
set "PATH=%UCRT64_DIR%\bin;%PATH%"
if not exist build mkdir build
gcc -std=c99 -Wall -Wextra -Wpedantic -Isrc -DUI_PREVIEW ^
    src/ui/preview.c src/ui/ui.c src/player/player.c src/campus/campus.c ^
    -o build/UI-Preview.exe -lraylib -lopengl32 -lgdi32 -lwinmm -lm
if errorlevel 1 exit /b 1
build\UI-Preview.exe
