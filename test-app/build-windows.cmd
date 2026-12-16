@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
set "CMAKE=C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin\cmake.exe"
set "NINJA=C:\Programms\CLion 2026.1.3\bin\ninja\win\x64\ninja.exe"
"%CMAKE%" -S "C:\Storage\Github\thatdoit\test-app" -B "C:\Storage\Github\thatdoit\test-app\build-windows" -G Ninja -DCMAKE_MAKE_PROGRAM="%NINJA%" -DCMAKE_PREFIX_PATH="C:/Qt/6.8.2/msvc2022_64" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 2
"%CMAKE%" --build "C:\Storage\Github\thatdoit\test-app\build-windows"
if errorlevel 1 exit /b 3
set "PATH=C:\Qt\6.8.2\msvc2022_64\bin;%PATH%"
start "" /wait "C:\Storage\Github\thatdoit\test-app\build-windows\ThatDoItTest.exe" --smoke-test
if errorlevel 1 exit /b 4
exit /b 0
