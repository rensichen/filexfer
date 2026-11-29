@echo off
REM ============================================================
REM  build.bat - build both the CLI and the GUI version
REM
REM  Notes:
REM   * no parenthesized blocks, because the compiler path contains "(x86)"
REM   * MinGW\bin must be on PATH, otherwise cc1plus.exe silently fails
REM     with STATUS_DLL_NOT_FOUND (exit code -1073741515)
REM   * windres is invoked through the 8.3 short path, because it builds
REM     its preprocessor command line without quoting
REM ============================================================
setlocal

set "MINGW=C:\Program Files (x86)\Dev-Cpp\MinGW64"
set "ROOT=%~dp0"
set "SRC=%~dp0src"
set "BIN=%~dp0bin"

if not exist "%MINGW%\bin\g++.exe" goto no_mingw

set "PATH=%MINGW%\bin;%PATH%"
for %%I in ("%MINGW%") do set "MINGWSHORT=%%~sI"

if not exist "%BIN%" mkdir "%BIN%"

echo [1/3] compiling resources ...
pushd "%SRC%"
"%MINGWSHORT%\bin\windres.exe" --use-temp-file app.rc -O coff -o "%BIN%\app.res"
if errorlevel 1 goto res_failed
popd

echo [2/3] building CLI  (bin\filexfer.exe) ...
"%MINGW%\bin\g++.exe" -std=c++17 -O2 -Wall -Wextra -static -o "%BIN%\filexfer.exe" "%SRC%\filexfer.cpp" -lws2_32
if errorlevel 1 goto cli_failed

echo [3/3] building GUI  (bin\filexfer-gui.exe) ...
"%MINGW%\bin\g++.exe" -std=c++17 -O2 -DUNICODE -D_UNICODE -municode -mwindows -Wall -Wextra -static ^
    -o "%BIN%\filexfer-gui.exe" "%SRC%\gui.cpp" "%BIN%\app.res" ^
    -lws2_32 -lcomctl32 -lshell32 -lole32 -lgdi32 -lgdiplus -lcomdlg32 -luser32
if errorlevel 1 goto gui_failed

echo.
echo ============================================
echo  BUILD OK
echo   GUI : %BIN%\filexfer-gui.exe
echo   CLI : %BIN%\filexfer.exe
echo ============================================
goto done

:no_mingw
echo [ERROR] MinGW not found: %MINGW%\bin\g++.exe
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
