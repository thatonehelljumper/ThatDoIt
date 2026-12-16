@echo off
setlocal

for %%I in ("%~dp0..") do set "SOURCE_DIR=%%~fI"
if not defined BUILD_DIR set "BUILD_DIR=%SOURCE_DIR%\build\windows-msvc-release"
if not defined CMAKE set "CMAKE=C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin\cmake.exe"
if not defined NINJA set "NINJA=C:\Programms\CLion 2026.1.3\bin\ninja\win\x64\ninja.exe"
if not defined QT_WINDOWS set "QT_WINDOWS=C:\Qt\6.8.2\msvc2022_64"
if not defined VS_DEV_CMD set "VS_DEV_CMD=C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\Tools\VsDevCmd.bat"
for %%I in ("%CMAKE%") do set "CTEST=%%~dpIctest.exe"

if not exist "%VS_DEV_CMD%" exit /b 5
call "%VS_DEV_CMD%" -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 1

"%CMAKE%" -S "%SOURCE_DIR%" -B "%BUILD_DIR%" -G Ninja ^
  -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_PREFIX_PATH="%QT_WINDOWS%" ^
  -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 2

"%CMAKE%" --build "%BUILD_DIR%"
if errorlevel 1 exit /b 3

set "PATH=%QT_WINDOWS%\bin;%PATH%"
"%CTEST%" --test-dir "%BUILD_DIR%" --output-on-failure -C Release
if errorlevel 1 exit /b 4

set "APP=%BUILD_DIR%\bin\ThatDoIt.exe"
if not exist "%APP%" exit /b 6

"%QT_WINDOWS%\bin\windeployqt.exe" ^
  --release --compiler-runtime ^
  --qmldir "%SOURCE_DIR%\src\ui" ^
  --dir "%BUILD_DIR%\bin" ^
  "%APP%"
if errorlevel 1 exit /b 8

rem Проверяем автономный комплект без Qt и инструментов сборки в PATH.
set "PATH=%SystemRoot%\System32"
start "" /wait "%APP%" --smoke-test
if errorlevel 1 exit /b 7

echo Windows standalone application and smoke test passed: "%APP%"
exit /b 0
