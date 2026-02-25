@echo off
setlocal

echo === FolderCensus Build ===
echo.

:: Try MSVC first
where cl.exe >nul 2>&1
if %ERRORLEVEL% == 0 (
    echo Building with MSVC...
    rc.exe /nologo foldercensus.rc
    cl.exe /nologo /O2 /W4 /WX /DUNICODE /D_UNICODE ^
        foldercensus.c foldercensus.res ^
        /Fe:FolderCensus.exe ^
        /link /SUBSYSTEM:WINDOWS ^
        kernel32.lib user32.lib gdi32.lib comctl32.lib ^
        ole32.lib uuid.lib shell32.lib shlwapi.lib
    if %ERRORLEVEL% == 0 (
        echo.
        echo Build succeeded: FolderCensus.exe
        for %%F in (FolderCensus.exe) do echo Size: %%~zF bytes
        :: Clean up intermediate files
        del /q foldercensus.obj 2>nul
        del /q foldercensus.res 2>nul
    ) else (
        echo Build FAILED.
        exit /b 1
    )
    goto :done
)

:: Try MinGW
where gcc.exe >nul 2>&1
if %ERRORLEVEL% == 0 (
    echo Building with MinGW...
    windres foldercensus.rc -o foldercensus_res.o
    gcc -O2 -Wall -Wextra -DUNICODE -D_UNICODE -mwindows ^
        -o FolderCensus.exe ^
        foldercensus.c foldercensus_res.o ^
        -lkernel32 -luser32 -lgdi32 -lcomctl32 ^
        -lole32 -luuid -lshell32 -lshlwapi
    if %ERRORLEVEL% == 0 (
        echo.
        echo Build succeeded: FolderCensus.exe
        for %%F in (FolderCensus.exe) do echo Size: %%~zF bytes
        del /q foldercensus_res.o 2>nul
    ) else (
        echo Build FAILED.
        exit /b 1
    )
    goto :done
)

echo ERROR: No compiler found. Run from a Visual Studio Developer Command Prompt
echo        or ensure MinGW gcc.exe is on PATH.
exit /b 1

:done
echo.
echo Done.
endlocal
