@echo off
chcp 65001 >nul
echo Сборка QuickSymlink...

:: Попытка компиляции через g++ (MinGW)
where g++ >nul 2>nul
if %ERRORLEVEL% equ 0 (
    g++ -O2 -std=c++17 -municode -mwindows -static -s main.cpp -o QuickSymlink.exe -luuid -lshell32 -lole32 -lshlwapi -ladvapi32
    if %ERRORLEVEL% equ 0 goto done
)

:: Попытка компиляции через MSVC cl
where cl >nul 2>nul
if %ERRORLEVEL% equ 0 (
    cl.exe /nologo /O2 /std:c++17 /EHsc /utf-8 main.cpp /Fe:QuickSymlink.exe /link /SUBSYSTEM:WINDOWS shell32.lib ole32.lib shlwapi.lib advapi32.lib uuid.lib
    if %ERRORLEVEL% equ 0 goto done
)

:: Попытка компиляции через clang++
where clang++ >nul 2>nul
if %ERRORLEVEL% equ 0 (
    clang++ -O2 -std=c++17 -municode -mwindows -static main.cpp -o QuickSymlink.exe -luuid -lshell32 -lole32 -lshlwapi -ladvapi32
    if %ERRORLEVEL% equ 0 goto done
)

echo [!] Ошибка при сборке или компилятор не найден.
pause
exit /b 1

:done
echo [OK] Сборка завершена успешно! Файл: QuickSymlink.exe
pause
