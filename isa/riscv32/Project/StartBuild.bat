@echo off
setlocal

cd /d "%~dp0" || exit /b 1
set "RESULT=0"
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=firmware"

if /i "%PRESET%"=="clean" (
    for %%D in (Build Build-rvc Build-debug Firmware) do (
        if exist "%%D" rmdir /s /q "%%D"
    )
    echo Cleaned build directories and Firmware.
    goto done
)

echo Configuring [%PRESET%]...
cmake --preset "%PRESET%" || goto failed

echo Building [%PRESET%]...
cmake --build --preset "%PRESET%" || goto failed

echo.
echo Build OK
echo Firmware: %CD%\Firmware
goto done

:failed
set "RESULT=%ERRORLEVEL%"
echo.
echo Build failed with exit code %RESULT%.

:done
endlocal & exit /b %RESULT%
