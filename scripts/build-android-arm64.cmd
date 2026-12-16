@echo off
setlocal

for %%I in ("%~dp0..") do set "SOURCE_DIR=%%~fI"
if not defined BUILD_TYPE set "BUILD_TYPE=Release"
if /I "%BUILD_TYPE%"=="Debug" (set "BUILD_DIR_NAME=android-arm64-debug") else (set "BUILD_DIR_NAME=android-arm64-release")
if not defined BUILD_DIR set "BUILD_DIR=%SOURCE_DIR%\build\%BUILD_DIR_NAME%"
if not defined CMAKE set "CMAKE=C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin\cmake.exe"
if not defined NINJA set "NINJA=C:\Programms\CLion 2026.1.3\bin\ninja\win\x64\ninja.exe"
if not defined QT_ANDROID set "QT_ANDROID=C:\Qt\6.8.2\android_arm64_v8a"
if not defined JAVA_HOME set "JAVA_HOME=C:\Program Files (x86)\Android\openjdk\jdk-17.0.14"
if not defined ANDROID_HOME set "ANDROID_HOME=C:\Program Files (x86)\Android\android-sdk"
if not defined ANDROID_NDK_ROOT set "ANDROID_NDK_ROOT=%ANDROID_HOME%\ndk\26.1.10909125"
if not defined QT_HOST_PATH set "QT_HOST_PATH=C:\Qt\6.8.2\mingw_64"

set "ANDROID_SDK_ROOT=%ANDROID_HOME%"
set "ANDROID_NDK_HOME=%ANDROID_NDK_ROOT%"
if not defined GRADLE_USER_HOME set "GRADLE_USER_HOME=%BUILD_DIR%\gradle-home"
if not defined ANDROID_USER_HOME set "ANDROID_USER_HOME=%BUILD_DIR%\android-user"
set "PATH=%JAVA_HOME%\bin;%ANDROID_HOME%\platform-tools;%PATH%"

"%CMAKE%" -S "%SOURCE_DIR%" -B "%BUILD_DIR%" -G Ninja ^
  -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_TOOLCHAIN_FILE="%QT_ANDROID%/lib/cmake/Qt6/qt.toolchain.cmake" ^
  -DANDROID_NDK_ROOT="%ANDROID_NDK_ROOT%" ^
  -DANDROID_ABI=arm64-v8a ^
  -DANDROID_PLATFORM=android-26 ^
  -DANDROID_SDK_ROOT="%ANDROID_SDK_ROOT%" ^
  -DQT_HOST_PATH="%QT_HOST_PATH%" ^
  -DCMAKE_BUILD_TYPE=%BUILD_TYPE%
if errorlevel 1 exit /b 2

"%CMAKE%" --build "%BUILD_DIR%"
if errorlevel 1 exit /b 3

set "APK=%BUILD_DIR%\android-build\ThatDoIt.apk"
if not exist "%APK%" exit /b 4
for %%I in ("%APK%") do if %%~zI==0 exit /b 4

if exist "%BUILD_DIR%\android-build\gradlew.bat" (
  pushd "%BUILD_DIR%\android-build"
  call gradlew.bat --stop >nul
  popd
)

if /I "%BUILD_TYPE%"=="Debug" (
  call "%ANDROID_HOME%\build-tools\35.0.0\apksigner.bat" verify --verbose "%APK%"
  if errorlevel 1 exit /b 5
  echo Android arm64 debug-signed test APK built: "%APK%"
) else (
  echo Android arm64 unsigned Release APK built: "%APK%"
)
exit /b 0
