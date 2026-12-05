@echo off
REM ============================================================
REM  build.bat - build both the CLI and the GUI version
REM
REM  Notes (keep this file ASCII-only: cmd.exe reads .bat in the
REM  OEM codepage, so non-ASCII comments break on GBK systems):
REM
REM   * no parenthesized blocks, because the compiler path contains "(x86)"
REM   * MinGW\bin must be on PATH, otherwise cc1plus.exe silently fails
REM     with STATUS_DLL_NOT_FOUND (exit code -1073741515)
REM   * windres is invoked through the 8.3 short path, because it builds
REM     its preprocessor command line without quoting
REM
REM  Toolchain lookup order:
REM   1) .\toolchain\mingw64                      (portable copy, preferred)
REM   2) C:\Program Files (x86)\Dev-Cpp\MinGW64   (the usual Dev-Cpp bundle)
REM   3) %MINGW_ROOT%                             (manual override)
REM ============================================================
setlocal

set "ROOT=%~dp0"
set "SRC=%~dp0src"
set "BIN=%~dp0bin"

REM ---- build temp dir ----
REM Some restricted environments (sandboxed / read-only TEMP) make gcc fail
REM with "Cannot create temporary file", so point TMP at the repo instead.
set "BUILDTMP=%ROOT%.build-tmp"
if not exist "%BUILDTMP%" mkdir "%BUILDTMP%"
set "TMP=%BUILDTMP%"
set "TEMP=%BUILDTMP%"

REM ---- locate a 64-bit MinGW-w64 ----
set "MINGW=%ROOT%toolchain\mingw64"
if exist "%MINGW%\bin\g++.exe" goto have_mingw
set "MINGW=C:\Program Files (x86)\Dev-Cpp\MinGW64"
if exist "%MINGW%\bin\g++.exe" goto have_mingw
set "MINGW=%MINGW_ROOT%"
if exist "%MINGW%\bin\g++.exe" goto have_mingw
goto no_mingw

:have_mingw
set "PATH=%MINGW%\bin;%PATH%"
for %%I in ("%MINGW%") do set "MINGWSHORT=%%~sI"

if not exist "%BIN%" mkdir "%BIN%"

echo [1/3] compiling resources ...
pushd "%SRC%"
REM --codepage=65001: the .rc files are UTF-8; without this windres decodes
REM them in the OEM codepage and the Chinese VERSIONINFO strings end up as
REM mojibake in the exe properties / Task Manager.
"%MINGWSHORT%\bin\windres.exe" --codepage=65001 app.rc -O coff -o "%BIN%\app.res"
if errorlevel 1 goto res_failed
"%MINGWSHORT%\bin\windres.exe" --codepage=65001 cli.rc -O coff -o "%BIN%\cli.res"
if errorlevel 1 goto res_failed
popd

echo [2/3] building CLI  (bin\filexfer.exe) ...
"%MINGW%\bin\g++.exe" -std=c++17 -O2 -s -finput-charset=UTF-8 -fexec-charset=UTF-8 ^
    -Wall -Wextra -static -o "%BIN%\filexfer.exe" "%SRC%\filexfer.cpp" ^
    "%BIN%\cli.res" ^
    -lws2_32 -liphlpapi
if errorlevel 1 goto cli_failed

echo [3/3] building GUI  (bin\filexfer-gui.exe) ...
"%MINGW%\bin\g++.exe" -std=c++17 -O2 -s -finput-charset=UTF-8 -fexec-charset=UTF-8 ^
    -DUNICODE -D_UNICODE -municode -mwindows -Wall -Wextra -static ^
    -o "%BIN%\filexfer-gui.exe" "%SRC%\gui.cpp" "%BIN%\app.res" ^
    -ladvapi32 -lws2_32 -liphlpapi -lcomctl32 -lshell32 -lole32 -lgdi32 -lgdiplus ^
    -lcomdlg32 -luser32 -ldwmapi -lmsimg32
if errorlevel 1 goto gui_failed

echo.
echo ============================================
echo  BUILD OK
echo   MINGW: %MINGW%
echo   GUI : %BIN%\filexfer-gui.exe
echo   CLI : %BIN%\filexfer.exe
echo ============================================
goto done

:no_mingw
echo [ERROR] 64-bit MinGW-w64 not found.
echo         Set MINGW_ROOT to your MinGW-w64 root,
echo         or install Dev-Cpp with the MinGW64 compiler,
echo         or unpack a portable toolchain into toolchain\mingw64.
goto fail

:res_failed
popd
echo [ERROR] resource compilation failed
goto fail

:cli_failed
echo [ERROR] CLI build failed
goto fail

:gui_failed
echo [ERROR] GUI build failed
goto fail

:fail
endlocal
exit /b 1

:done
endlocal
exit /b 0
