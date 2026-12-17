@echo off
rem LPDFR - builds build\LPDFR.asi with Visual Studio 2022 (or its Build Tools, C++ workload).
setlocal EnableExtensions
cd /d "%~dp0"
echo %CMDCMDLINE% | findstr /I /C:"/c " >nul && set "PAUSE_AT_END=1"

set "SDK=%~dp0sdk\vicehook"
if not exist build mkdir build

where cl >nul 2>&1
if not errorlevel 1 goto have_cl
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto try_default
call "%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > build\vs.txt 2>nul
set "VSDIR="
set /p VSDIR=<build\vs.txt
del build\vs.txt >nul 2>&1
if defined VSDIR if exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%VSDIR%\VC\Auxiliary\Build\vcvars64.bat"
:try_default
if not defined VCVARS for %%E in (Community Professional Enterprise BuildTools) do (
  if exist "%ProgramFiles%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
)
if not defined VCVARS (
  echo Visual Studio's C++ compiler was not found. Install Visual Studio 2022 with
  echo "Desktop development with C++" and run this again.
  goto fail
)
call "%VCVARS%" >nul 2>&1
:have_cl

lib /nologo /machine:x64 /def:"%SDK%\ViceHook.def" /out:build\ViceHook.lib >nul
if errorlevel 1 goto fail

echo Building LPDFR.asi...
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%SDK%\inc" /Isrc /Fobuild\ src\*.cpp /link /LIBPATH:build ViceHook.lib user32.lib winmm.lib ole32.lib winhttp.lib /OUT:build\LPDFR.asi
if errorlevel 1 goto fail

echo.
echo Built build\LPDFR.asi
echo Copy it into the mods folder of your GTA VI port, next to ViceHook.dll.
goto done

:fail
echo.
echo Build stopped.
set "BUILD_FAILED=1"

:done
if defined PAUSE_AT_END pause
if defined BUILD_FAILED exit /b 1
exit /b 0
