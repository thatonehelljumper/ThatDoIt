# Сборка ThatDoIt на этой машине: инструкция для агентов

Документ фиксирует фактически проверенные пути и команды для C++/Qt 6. Его задача — избавить агентов от повторного поиска инструментов по всему диску.

Сначала используйте пути из этого документа и проверяйте конкретный файл или команду. Не сканируйте весь диск и не переустанавливайте компоненты без необходимости.

## 1. Что уже проверено

- Windows x64: настройка CMake, компиляция MSVC, запуск Qt-приложения и создание автономного ZIP работают.
- Android `arm64-v8a`: настройка CMake, компиляция NDK, Gradle и создание Release APK работают.
- Qt 6.8.2 содержит необходимые модули Core、Quick、QML、QuickControls2、SQL、Network и Test.
- Debug APK установлен и проверен на iQOO Neo 10 (I2405), Android 16, `arm64-v8a`: запуск, миграция хранилища, сопряжение с Windows и двусторонняя LAN-синхронизация работают. Устройство по-прежнему не требуется для самой сборки APK.

## 2. Проверенные пути

| Компонент | Версия | Путь |
|---|---|---|
| Visual Studio 2022 Professional | MSVC 19.44.35230 | `C:\Program Files\Microsoft Visual Studio\2022\Professional` |
| Командная среда MSVC x64 | — | `C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\Tools\VsDevCmd.bat` |
| Компилятор MSVC x64 | 19.44.35230 | `C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe` |
| CLion | 2026.1.3 | `C:\Programms\CLion 2026.1.3` |
| CMake | 4.2.2 | `C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin\cmake.exe` |
| Ninja | 1.13.2 | `C:\Programms\CLion 2026.1.3\bin\ninja\win\x64\ninja.exe` |
| Qt Windows MSVC | 6.8.2 | `C:\Qt\6.8.2\msvc2022_64` |
| Qt Windows `qmake` | 6.8.2 | `C:\Qt\6.8.2\msvc2022_64\bin\qmake.exe` |
| `windeployqt` | 6.8.2 | `C:\Qt\6.8.2\msvc2022_64\bin\windeployqt.exe` |
| Qt Android ARM64 | 6.8.2 | `C:\Qt\6.8.2\android_arm64_v8a` |
| Qt Android toolchain | 6.8.2 | `C:\Qt\6.8.2\android_arm64_v8a\lib\cmake\Qt6\qt.toolchain.cmake` |
| Qt host MinGW | 6.8.2 | `C:\Qt\6.8.2\mingw_64` |
| `androiddeployqt` | 6.8.2 | `C:\Qt\6.8.2\mingw_64\bin\androiddeployqt.exe` |
| JDK | 17.0.14 | `C:\Program Files (x86)\Android\openjdk\jdk-17.0.14` |
| Android SDK | — | `C:\Program Files (x86)\Android\android-sdk` |
| Android NDK | r26b, 26.1.10909125 | `C:\Program Files (x86)\Android\android-sdk\ndk\26.1.10909125` |
| `adb` | 34.0.5 | `C:\Program Files (x86)\Android\android-sdk\platform-tools\adb.exe` |
| `sdkmanager` | cmdline-tools 12.0 | `C:\Program Files (x86)\Android\android-sdk\cmdline-tools\12.0\bin\sdkmanager.bat` |

**Важно:** `msvc2022_64` — комплект для Windows-приложения. `mingw_64` в текущей конфигурации нужен как `QT_HOST_PATH` для Android-сборки, а не как замена MSVC-комплекту.

## 3. Переменные окружения

Для пользователя уже настроены:

```text
JAVA_HOME=C:\Program Files (x86)\Android\openjdk\jdk-17.0.14
ANDROID_HOME=C:\Program Files (x86)\Android\android-sdk
ANDROID_SDK_ROOT=C:\Program Files (x86)\Android\android-sdk
ANDROID_NDK_HOME=C:\Program Files (x86)\Android\android-sdk\ndk\26.1.10909125
ANDROID_NDK_ROOT=C:\Program Files (x86)\Android\android-sdk\ndk\26.1.10909125
```

В пользовательский `PATH` добавлены:

```text
C:\Program Files (x86)\Android\openjdk\jdk-17.0.14\bin
C:\Program Files (x86)\Android\android-sdk\platform-tools
C:\Program Files (x86)\Android\android-sdk\cmdline-tools\12.0\bin
C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin
C:\Programms\CLion 2026.1.3\bin\ninja\win\x64
```

После изменения переменных нужно открыть новый терминал и перезапустить CLion. В сборочных скриптах всё равно рекомендуется задавать переменные явно через `setlocal`/`set`: это делает сборку воспроизводимой.

Быстрая проверка нового терминала:

```bat
cmake --version
ninja --version
java -version
javac -version
adb version
```

## 4. Windows: уже готовый тестовый проект

Проверенный пример находится здесь:

```text
C:\Storage\Github\thatdoit\test-app
```

Для полной пересборки и автоматической проверки запуска выполните в `cmd.exe`:

```bat
cd /d C:\Storage\Github\thatdoit\test-app
build-windows.cmd
```

Скрипт использует MSVC、CMake、Ninja и Qt MSVC. Ожидаемый результат:

```text
C:\Storage\Github\thatdoit\test-app\build-windows\ThatDoItTest.exe
```

У тестового приложения есть параметр `--smoke-test`: оно открывает интерфейс и автоматически завершается примерно через 1,5 секунды. Этот параметр относится только к тестовому приложению, а не к Qt вообще.

Автономный комплект создаётся в:

```text
C:\Storage\Github\thatdoit\test-app\dist\ThatDoItTest
```

Готовый архив:

```text
C:\Storage\Github\thatdoit\test-app\ThatDoItTest-Windows-x64.zip
```

## 5. Windows: шаблон сборки основного проекта

Команды ниже предназначены для проекта с `CMakeLists.txt` в корне репозитория. Выполнять их нужно в `cmd.exe`.

```bat
@echo off
setlocal

set "SOURCE_DIR=C:\Storage\Github\thatdoit"
set "BUILD_DIR=C:\Storage\Github\thatdoit\build\windows-msvc-release"
set "CMAKE=C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin\cmake.exe"
set "NINJA=C:\Programms\CLion 2026.1.3\bin\ninja\win\x64\ninja.exe"

call "C:\Program Files\Microsoft Visual Studio\2022\Professional\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 1

"%CMAKE%" -S "%SOURCE_DIR%" -B "%BUILD_DIR%" -G Ninja ^
  -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_PREFIX_PATH="C:/Qt/6.8.2/msvc2022_64" ^
  -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 2

"%CMAKE%" --build "%BUILD_DIR%"
if errorlevel 1 exit /b 3
```

Для Debug замените каталог сборки и значение `CMAKE_BUILD_TYPE` на `Debug`.

Предупреждения об отсутствии Vulkan headers и `pthread_create` при конфигурации текущего MSVC-проекта некритичны: проверенная сборка успешно завершилась с этими сообщениями.

## 6. Windows: автономная поставка

Одного EXE недостаточно: рядом должны быть Qt DLL、QML-модули、плагины и при необходимости MSVC runtime.

Для проверенного тестового приложения:

```bat
set "SOURCE_DIR=C:\Storage\Github\thatdoit\test-app"
set "BUILD_DIR=C:\Storage\Github\thatdoit\test-app\build-windows"
set "DIST_DIR=C:\Storage\Github\thatdoit\test-app\dist\ThatDoItTest"

"C:\Qt\6.8.2\msvc2022_64\bin\windeployqt.exe" ^
  --release --compiler-runtime ^
  --qmldir "%SOURCE_DIR%" ^
  --dir "%DIST_DIR%" ^
  "%BUILD_DIR%\ThatDoItTest.exe"

copy /y "%BUILD_DIR%\ThatDoItTest.exe" "%DIST_DIR%\ThatDoItTest.exe"
start "" /wait "%DIST_DIR%\ThatDoItTest.exe" --smoke-test
```

Для основного проекта замените имя EXE и каталоги. После `windeployqt` проверяйте именно EXE из `DIST_DIR`, а не только из каталога CMake: иначе можно не заметить отсутствующие QML-плагины.

`windeployqt` может добавить неиспользуемые QML-стили и переводы. Большой размер первого архива преимущественно связан с Qt runtime, а не с объёмом бизнес-логики. Оптимизацию комплекта выполняйте только после проверки автономного запуска.

## 7. Android: шаблон Release-сборки APK

Шаблон рассчитан на CMake-проект с `qt_add_executable`. Замените `SOURCE_DIR`、каталог сборки и ожидаемое имя APK при переносе в основной проект.

```bat
@echo off
setlocal

set "SOURCE_DIR=C:\Storage\Github\thatdoit\test-app"
set "BUILD_DIR=C:\Storage\Github\thatdoit\test-app\build-android-arm64"
set "CMAKE=C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin\cmake.exe"
set "NINJA=C:\Programms\CLion 2026.1.3\bin\ninja\win\x64\ninja.exe"

set "JAVA_HOME=C:\Program Files (x86)\Android\openjdk\jdk-17.0.14"
set "ANDROID_HOME=C:\Program Files (x86)\Android\android-sdk"
set "ANDROID_SDK_ROOT=%ANDROID_HOME%"
set "ANDROID_NDK_ROOT=C:\Program Files (x86)\Android\android-sdk\ndk\26.1.10909125"
set "ANDROID_NDK_HOME=%ANDROID_NDK_ROOT%"
set "QT_HOST_PATH=C:\Qt\6.8.2\mingw_64"

rem Локальные каталоги не засоряют пользовательский Gradle/Android-кэш.
set "GRADLE_USER_HOME=%BUILD_DIR%\gradle-home"
set "ANDROID_USER_HOME=%BUILD_DIR%\android-user"
set "PATH=%JAVA_HOME%\bin;%ANDROID_HOME%\platform-tools;%PATH%"

"%CMAKE%" -S "%SOURCE_DIR%" -B "%BUILD_DIR%" -G Ninja ^
  -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_TOOLCHAIN_FILE="C:/Qt/6.8.2/android_arm64_v8a/lib/cmake/Qt6/qt.toolchain.cmake" ^
  -DANDROID_NDK_ROOT="%ANDROID_NDK_ROOT%" ^
  -DANDROID_ABI=arm64-v8a ^
  -DANDROID_PLATFORM=android-26 ^
  -DANDROID_SDK_ROOT="%ANDROID_SDK_ROOT%" ^
  -DQT_HOST_PATH="%QT_HOST_PATH%" ^
  -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 2

"%CMAKE%" --build "%BUILD_DIR%"
if errorlevel 1 exit /b 3

if not exist "%BUILD_DIR%\android-build\ThatDoItTest.apk" exit /b 4
```

Ожидаемый APK для этого шаблона:

```text
C:\Storage\Github\thatdoit\test-app\build-android-arm64\android-build\ThatDoItTest.apk
```

Release APK может быть неподписанным — это не ошибка компиляции. Для установки Release-сборки потребуется подпись; Debug-сборка обычно использует отладочную подпись.

При первой Android-сборке Gradle может скачивать зависимости, поэтому нужен доступ к сети. Отсутствие устройства или эмулятора не мешает созданию APK.

Для остановки Gradle-демона после проверки:

```bat
cd /d "%BUILD_DIR%\android-build"
gradlew.bat --stop
```

Эта команда должна выполняться с теми же `JAVA_HOME` и `GRADLE_USER_HOME`, что и сборка.

## 8. CLion: рекомендуемый Windows toolchain

Создайте или используйте toolchain MSVC с архитектурой `amd64`:

- **Visual Studio:** `C:\Program Files\Microsoft Visual Studio\2022\Professional`
- **C/C++ compiler:** `cl.exe` из таблицы выше или автоматически найденный компилятор MSVC.
- **CMake:** `C:\Programms\CLion 2026.1.3\bin\cmake\win\x64\bin\cmake.exe`
- **Build tool / Ninja:** `C:\Programms\CLion 2026.1.3\bin\ninja\win\x64\ninja.exe`
- **Generator:** `Ninja`
- **CMake options:** `-DCMAKE_PREFIX_PATH=C:/Qt/6.8.2/msvc2022_64`
- **Build type:** `Release` для проверки поставки, `Debug` для разработки.

CDB не установлен, но для компиляции он не требуется. В CLion доступны bundled GDB/LLDB; не начинайте поиск или установку CDB только ради текущей сборки.

Android APK удобнее собирать отдельным `cmd`-скриптом из раздела 7: кроме C++-компиляции нужны `androiddeployqt`、Gradle и упаковка APK.

## 9. Правила для агентов

1. Не ищите инструменты по всему `C:\`: сначала проверьте точные пути из таблицы.
2. Проверяйте работоспособность командой (`cmake --version`、запуск `cl.exe` через `VsDevCmd.bat`、тестовая сборка), а не наличием ярлыков.
3. Не смешивайте Qt MSVC и Qt MinGW в одной Windows-сборке.
4. Для Android обязательно задайте `QT_HOST_PATH`、SDK、JDK 17 и NDK r26b.
5. Не требуйте устройство для сборки APK. Устройство нужно только для установки、запуска и отладки.
6. Не удаляйте пользовательские кэши и не меняйте системные настройки ради тестовой сборки. Используйте локальные `GRADLE_USER_HOME` и `ANDROID_USER_HOME`.
7. Не сообщайте об успехе только по завершению CMake. Для Windows запустите EXE; для Android проверьте фактическое наличие APK и ненулевой размер.
8. Для автономной Windows-поставки проверяйте копию из `DIST_DIR` без Qt в `PATH`.
9. Не удаляйте и не перезаписывайте существующие изменения пользователя в репозитории.
10. Отдельный системный Git и эмулятор Android не настраивались в рамках этих исправлений; они не нужны для уже проверенной компиляции Windows и Android.
