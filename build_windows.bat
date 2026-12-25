@echo off
setlocal
chcp 65001 >nul

echo === Building PiBench x86_64 Windows ===

set CC=
set WINDRES=

where clang >nul 2>nul && set CC=clang
where llvm-windres >nul 2>nul && set WINDRES=llvm-windres

if "%CC%"=="" (
    where gcc >nul 2>nul && set CC=gcc
    where windres >nul 2>nul && set WINDRES=windres
)

if "%CC%"=="" (
    echo [ERROR] No C compiler found - clang or gcc. Please install LLVM-MinGW or MinGW-w64.
    exit /b 1
)

if not exist dist mkdir dist
if not exist build mkdir build

echo Using compiler: %CC%
if not "%WINDRES%"=="" (
    echo Compiling resources...
    %WINDRES% platform\windows\app.rc -O coff -o build\app_res.o
    if errorlevel 1 exit /b 1
    set RES_OBJ=build\app_res.o
) else (
    set RES_OBJ=
)

echo Compiling GUI executable (dist\PiBench_x64.exe)...
%CC% -std=c99 -O3 -Wall -Wextra -Icore -mwindows -municode -static ^
    core\pi_bigint.c core\pi_bench.c ^
    platform\windows\pi_pal_win32.c ^
    platform\windows\gui_main.c %RES_OBJ% ^
    -lcomctl32 -lgdi32 -luser32 -ladvapi32 ^
    -o dist\PiBench_x64.exe
if errorlevel 1 exit /b 1

echo Compiling CLI executable (dist\PiBench_cli.exe)...
%CC% -std=c99 -O3 -Wall -Wextra -Icore -static ^
    core\pi_bigint.c core\pi_bench.c ^
    platform\windows\pi_pal_win32.c ^
    platform\windows\cli_main.c ^
    -ladvapi32 ^
    -o dist\PiBench_cli.exe
if errorlevel 1 exit /b 1

echo === Build succeeded! ===
dir dist\*.exe
