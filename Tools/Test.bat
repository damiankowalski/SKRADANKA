@echo off
rem Runs the unit tests and the headless feature-test scene.
rem Usage: Tools\Test.bat [debug|release]   (default: debug). Extra arguments go to ctest, e.g. -L gpu.
setlocal
set PRESET=%~1
if "%PRESET%"=="" set PRESET=debug
set EXTRA=
rem "shift /1" leaves %0, which finds the scripts' folder below.
:next
shift /1
if "%~1"=="" goto run
set EXTRA=%EXTRA% %1
goto next
:run

call "%~dp0VsDevEnv.bat" || exit /b 1
pushd "%~dp0.."
ctest --preset %PRESET%%EXTRA% || (popd & exit /b 1)
popd
