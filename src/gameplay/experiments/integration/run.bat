@echo off
setlocal
cd /d "%~dp0..\..\..\.." || exit /b 1
if not defined UCRT64_DIR set "UCRT64_DIR=C:\msys64\ucrt64"
set "PATH=%UCRT64_DIR%\bin;%PATH%"
set "ref=cddfcb08522546090e9bcead5124cac3cf9e9d49"
git cat-file -e %ref% 2>nul || (
 echo Need develop snapshot %ref% locally. No network or checkout performed.
 exit /b 1
)
for /f %%i in ('powershell -NoProfile -Command "[guid]::NewGuid()"') do set "id=%%i"
if not defined id exit /b 1
set "out=%TEMP%\opencode\integration-%id%"
mkdir "%out%" || exit /b 1
echo Test folder: "%out%"
git archive -o "%out%\modules.tar" %ref% src/core src/campus src/player src/ui assets/ui assets/audio || exit /b 1
tar -xf "%out%\modules.tar" -C "%out%" || exit /b 1
set "g=src\gameplay"
set "r=%g%\render"
set "i=%g%\experiments\integration"
for %%d in (%g% %r% %i% assets\gameplay\models assets\gameplay\powerups) do mkdir "%out%\%%d"
for %%d in (%g% %r% %i%) do for %%e in (c h) do copy /y "%%d\*.%%e" "%out%\%%d\" >nul || exit /b 1
for %%e in (vs fs) do copy /y "%r%\*.%%e" "%out%\%r%\" >nul || exit /b 1
for %%e in (glb vs fs) do copy /y "assets\gameplay\models\*.%%e" "%out%\assets\gameplay\models\" >nul || exit /b 1
copy /y "assets\gameplay\powerups\*.png" "%out%\assets\gameplay\powerups\" >nul || exit /b 1
pushd "%out%" || exit /b 1
gcc -std=c99 -O2 -Wall -Wextra -Wpedantic -isystem src ^
 %i%\integration.c %i%\meter.c %i%\vfx.c %g%\bridge.c %g%\gameplay.c ^
 src\campus\campus.c src\player\player.c src\ui\ui.c ^
 %r%\renderer.c %r%\models.c %r%\items.c %r%\skills.c %r%\pipeline.c %r%\particles.c ^
 -lraylib -lopengl32 -lgdi32 -lwinmm -lpsapi -lm -o integration.exe
if errorlevel 1 exit /b 1
if /i "%~1"=="package" (
 copy /y "%UCRT64_DIR%\bin\libraylib.dll" . >nul || exit /b 1
 copy /y "%UCRT64_DIR%\bin\glfw3.dll" . >nul || exit /b 1
 tar -a -cf GameplayTest.zip integration.exe libraylib.dll glfw3.dll assets %r%\linear.fs %r%\surface.vs %r%\pvc.fs %r%\energy.fs %r%\medium.fs %r%\shield.fs %r%\post.fs || exit /b 1
 echo Package: "%out%\GameplayTest.zip"
 popd
 exit /b 0
)
integration.exe %*
set "rc=%errorlevel%"
echo Test folder: "%out%"
popd
exit /b %rc%
