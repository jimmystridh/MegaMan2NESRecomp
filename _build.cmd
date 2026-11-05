@echo off
rem Dev build: Release, recomp-ui, engine worktree overridable via NESRECOMP_ROOT_OVERRIDE.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" amd64 >nul
if errorlevel 1 exit /b 1
set "PATH=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "CMAKE=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "ROOT=%~dp0nesrecomp"
if not "%NESRECOMP_ROOT_OVERRIDE%"=="" set "ROOT=%NESRECOMP_ROOT_OVERRIDE%"
set "BUILD=%~dp0build"
if not "%1"=="" set "BUILD=%1"
"%CMAKE%" -S "%~dp0." -B "%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DNESRECOMP_ROOT="%ROOT%" -DPython3_EXECUTABLE=C:\Users\Matthew\AppData\Local\Programs\Python\Python312\python.exe %2 %3 %4
if errorlevel 1 exit /b 2
"%CMAKE%" --build "%BUILD%" -j 6
exit /b %errorlevel%
