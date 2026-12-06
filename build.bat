@echo off
rem Windows build - run from the "Developer Command Prompt for VS" (Visual Studio 2026).
rem   build.bat          -> builds the app (build\ASH45_artefacts\Release)
rem   build.bat tests    -> builds and runs the engine tests (no JUCE needed)
rem Optional: set JUCE_DIR to an existing JUCE checkout (default: .\JUCE, else JUCE is downloaded).
setlocal
set ROOT=%~dp0.
if /I "%~1"=="tests" goto tests
if "%JUCE_DIR%"=="" set JUCE_DIR=%ROOT%\JUCE
cmake -S "%ROOT%" -B "%ROOT%\build" -G "Visual Studio 18 2026" -A x64 -DJUCE_DIR="%JUCE_DIR%" || exit /b 1
cmake --build "%ROOT%\build" --config Release --target ASH45 --parallel 2 || exit /b 1
echo.
echo Pronto: %ROOT%\build\ASH45_artefacts\Release\ASH Studio 45 Native.exe
exit /b 0
:tests
cmake -S "%ROOT%" -B "%ROOT%\core-build" -G "Visual Studio 18 2026" -A x64 -DASH_CORE_ONLY=ON || exit /b 1
cmake --build "%ROOT%\core-build" --config Release --parallel 2 || exit /b 1
ctest --test-dir "%ROOT%\core-build" -C Release --output-on-failure
exit /b %errorlevel%
