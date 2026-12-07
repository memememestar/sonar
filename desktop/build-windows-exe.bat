@echo off
setlocal
cd /d "%~dp0"

echo Step 1/2: Building EchoPulseDesktop.jar...
pushd ..
if exist "gradlew.bat" (
    call gradlew.bat :desktop:jar
) else (
    gradle :desktop:jar
)
popd

if not exist "build\libs\EchoPulseDesktop.jar" (
    echo ERROR: Build failed. Make sure JDK 17+ is installed.
    pause
    exit /b 1
)

echo Step 2/2: Packaging native Windows EchoPulse.exe via jpackage...
if exist "build\windows-dist" rmdir /s /q "build\windows-dist"
jpackage ^
  --type app-image ^
  --name EchoPulse ^
  --input build\libs ^
  --main-jar EchoPulseDesktop.jar ^
  --main-class com.echopulse.desktop.EchoPulseDesktopApp ^
  --dest build\windows-dist

if errorlevel 1 (
    echo ERROR: jpackage failed. Ensure JDK 17+ (not JRE) is on PATH.
    pause
    exit /b 1
)

echo.
echo SUCCESS! Standalone Windows app created at:
echo   desktop\build\windows-dist\EchoPulse\EchoPulse.exe
pause
endlocal
