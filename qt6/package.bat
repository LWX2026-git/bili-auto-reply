@echo off
REM ============================================================
REM  打包 Qt6 版：把 exe、DLL、Qt 运行库、界面资源收进一个干净目录
REM ============================================================
setlocal
set QT=C:\Qt\6.8.3\msvc2022_64
set SRC=%~dp0
set BUILD=%SRC%build
set DIST=%SRC%..\消息自动回复程序-Qt6

echo === 清理目标目录 ===
if exist "%DIST%" rmdir /s /q "%DIST%"
mkdir "%DIST%"

echo === 拷贝主程序 ===
copy /y "%BUILD%\BigFishReplyQt.exe" "%DIST%\消息自动回复程序.exe" >nul || goto fail

echo === 拷贝业务层 DLL ===
for %%D in (bf_core bf_bili bf_ai bf_engine bf_report bf_net) do (
    copy /y "%SRC%..\release\%%D.dll" "%DIST%\" >nul || goto fail
)

echo === 部署 Qt 运行库 ===
"%QT%\bin\windeployqt.exe" --release --no-translations --no-system-d3d-compiler --no-opengl-sw "%DIST%\消息自动回复程序.exe" || goto fail

echo === 拷贝数据目录（如果旧版已有配置） ===
if exist "%SRC%..\消息自动回复程序\data" (
    xcopy /e /i /y /q "%SRC%..\消息自动回复程序\data" "%DIST%\data\" >nul
    echo     已复用旧版 data 目录
) else (
    mkdir "%DIST%\data"
)

echo === 拷贝说明文档 ===
if exist "%SRC%..\消息自动回复程序\使用说明.md" (
    copy /y "%SRC%..\消息自动回复程序\使用说明.md" "%DIST%\" >nul
)

echo.
echo === 完成 ===
dir /b "%DIST%"
exit /b 0

:fail
echo.
echo *** 打包失败 ***
exit /b 1
