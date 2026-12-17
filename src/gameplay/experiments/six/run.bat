@echo off
setlocal
cd /d "%~dp0..\..\..\.."
if exist C:\msys64\ucrt64\bin\gcc.exe set "PATH=C:\msys64\ucrt64\bin;%PATH%"
if not exist build mkdir build
set "lab=src/gameplay/experiments"
set "flags=-O2 -std=c99 -Wall -Wextra -Wpedantic -Werror -isystem src"
set "files=%lab%/six/six.c %lab%/student_id/metrics.c src/player/player.c"
set "libs=-lopengl32 -lgdi32 -lwinmm -lpsapi -lm"
if not exist C:\msys64\ucrt64\lib\libraylib.a goto dynamic
gcc %flags% -DCOUNT_GL %files% C:/msys64/ucrt64/lib/libraylib.a -lglfw3 %libs% -o build/six.exe
if not errorlevel 1 goto ready
:dynamic
gcc %flags% %files% -lraylib %libs% -o build/six.exe
if errorlevel 1 exit /b 1
:ready
if "%~1"=="" (
 build\six.exe live
) else (
 build\six.exe %*
)
