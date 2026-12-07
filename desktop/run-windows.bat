@echo off
setlocal
cd /d "%~dp0"

if not exist "build\libs\EchoPulseDesktop.jar" (
    echo Building EchoPulse Desktop JAR...
    pushd ..
    if exist "gradlew.bat" (
        call gradlew.bat :desktop:jar
    ) else (
        gradle :desktop:jar
    )
    popd
)

if not exist "build\libs\EchoPulseDesktop.jar" (
    echo ERROR: Could not locate build\libs\EchoPulseDesktop.jar.
    echo Ensure Java 17+ and Gradle are installed, then run: gradle :desktop:jar
    pause
    exit /b 1
)

echo Launching EchoPulse Desktop...
start "" javaw -jar "build\libs\EchoPulseDesktop.jar"
endlocal
