@echo off
rem Zero Hour with the feature test arena, in its own build folder so a release build never contains it.
rem Multi instance: unattended runs must not get in the way of a game that is open.
setlocal

set "VSDEVCMD=C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\Common7\Tools\VsDevCmd.bat"
set "CMAKE_EXE=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

call "%VSDEVCMD%" -arch=x86 -host_arch=x64 -winsdk=10.0.19041.0
if errorlevel 1 exit /b %errorlevel%

"%CMAKE_EXE%" --preset win32 -B build\win32-featuretests -DRTS_FEATURE_TESTS=ON -DRTS_DEBUG_MULTI_INSTANCE=ON
if errorlevel 1 exit /b %errorlevel%

"%CMAKE_EXE%" --build build\win32-featuretests --config Release --target generalszh.exe
exit /b %errorlevel%
