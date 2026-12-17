@echo off
setlocal
cd /d "%~dp0" || exit /b 1

if not defined UCRT64_DIR set "UCRT64_DIR=C:\msys64\ucrt64"
set "PATH=%UCRT64_DIR%\bin;%PATH%"
where gcc.exe >nul 2>&1
if errorlevel 1 (
    echo GCC not found. See README.md for MSYS2 UCRT64 setup.
    exit /b 1
)

if not exist build mkdir build
gcc -std=c99 -O2 -Wall -Wextra -Wpedantic -Isrc ^
    src/main.c src/player/player.c src/campus/campus.c ^
    src/gameplay/gameplay.c src/gameplay/bridge.c src/ui/ui.c ^
    src/gameplay/render/renderer.c src/gameplay/render/models.c ^
    src/gameplay/render/items.c src/gameplay/render/skills.c ^
    src/gameplay/render/particles.c src/gameplay/render/pipeline.c ^
    -o build/NTNU-RUNINGMAN.exe -lraylib -lopengl32 -lgdi32 -lwinmm -lm
if errorlevel 1 exit /b 1

echo Built build\NTNU-RUNINGMAN.exe
if /i "%~1"=="run" build\NTNU-RUNINGMAN.exe
exit /b %errorlevel%
