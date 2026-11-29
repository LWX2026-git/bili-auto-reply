@echo off
setlocal
cd /d "%~dp0"

set "VC=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
set "OUT=release"
set "WV2INC=sdk\wv2\build\native\include"
set "WV2LIB=sdk\wv2\build\native\x64"

if not exist "%WV2INC%\WebView2.h" (
  echo [x] WebView2 SDK missing. Run fetch-sdk.bat first.
  exit /b 1
)

echo === clean ===
if not exist "%OUT%" mkdir "%OUT%"
if not exist "%OUT%\ui" mkdir "%OUT%\ui"
del /q "%OUT%\*.dll" "%OUT%\*.exe" "%OUT%\*.lib" "%OUT%\*.exp" 2>nul
rem data 鐩綍鏄敤鎴锋暟鎹紝缁濆涓嶈鍒?

echo === build dlls ===
call "%VC%" >nul 2>&1
if errorlevel 1 (
  echo [x] MSVC not found. Edit VC path in build.bat
  exit /b 1
)

cd src

cl /nologo /utf-8 /std:c++17 /EHsc /O2 /LD /I. bf_net.cpp /link /IMPLIB:..\%OUT%\bf_net.lib /OUT:..\%OUT%\bf_net.dll || goto fail
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /LD /I. bf_core.cpp /link /IMPLIB:..\%OUT%\bf_core.lib /OUT:..\%OUT%\bf_core.dll || goto fail
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /LD /I. bf_bili.cpp /link /LIBPATH:..\%OUT% /IMPLIB:..\%OUT%\bf_bili.lib ..\%OUT%\bf_net.lib ole32.lib /OUT:..\%OUT%\bf_bili.dll || goto fail
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /LD /I. bf_ai.cpp /link /LIBPATH:..\%OUT% /IMPLIB:..\%OUT%\bf_ai.lib ..\%OUT%\bf_net.lib /OUT:..\%OUT%\bf_ai.dll || goto fail
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /LD /I. bf_engine.cpp /link /LIBPATH:..\%OUT% /IMPLIB:..\%OUT%\bf_engine.lib ..\%OUT%\bf_core.lib ..\%OUT%\bf_bili.lib ..\%OUT%\bf_ai.lib ..\%OUT%\bf_net.lib /OUT:..\%OUT%\bf_engine.dll || goto fail
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /LD /I. bf_report.cpp /link /LIBPATH:..\%OUT% /IMPLIB:..\%OUT%\bf_report.lib ..\%OUT%\bf_core.lib ..\%OUT%\bf_bili.lib ..\%OUT%\bf_ai.lib ..\%OUT%\bf_net.lib /OUT:..\%OUT%\bf_report.dll || goto fail

echo === build exe ===
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /I. /I..\%WV2INC% main.cpp /link /LIBPATH:..\%WV2LIB% /LIBPATH:..\%OUT% WebView2LoaderStatic.lib bf_core.lib bf_bili.lib bf_ai.lib bf_engine.lib bf_report.lib bf_net.lib ole32.lib oleaut32.lib user32.lib shell32.lib dwmapi.lib gdi32.lib advapi32.lib /MANIFEST:EMBED /MANIFESTINPUT:app.manifest /SUBSYSTEM:WINDOWS /OUT:..\%OUT%\WhaleReply.exe || goto fail

cd ..

echo === copy runtime ===
rem WebView2 loader is statically linked; no WebView2Loader.dll needed
copy /y ui\index.html "%OUT%\ui\" >nul
copy /y ui\style.css "%OUT%\ui\" >nul
copy /y ui\app.js "%OUT%\ui\" >nul
copy /y ui\qrcode.js "%OUT%\ui\" >nul

echo.
echo === done ===
dir /b "%OUT%"
echo.
echo Output: %CD%\%OUT%
exit /b 0

:fail
echo.
echo [x] build failed
exit /b 1
