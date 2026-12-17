@echo off
setlocal
cd /d "%~dp0..\..\..\.."
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
if not exist build mkdir build
set "test=src/gameplay/experiments/road"
set "render=src/gameplay/render"
gcc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -isystem src -DGP_TEST ^
 %test%/road.c %test%/audit.c %test%/tests.c src/gameplay/gameplay.c src/player/player.c src/campus/campus.c ^
 %render%/renderer.c %render%/models.c %render%/items.c %render%/skills.c %render%/particles.c %render%/pipeline.c ^
 -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free ^
 C:/msys64/ucrt64/lib/libraylib.a -lglfw3 -lopengl32 -lgdi32 -lwinmm -lpsapi -lm -o build/road.exe
if errorlevel 1 exit /b 1
build\road.exe %*
