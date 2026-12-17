@echo off
setlocal
set "configuration=app"
set "flags="
if /i "%~1"=="sandbox" (
    set "configuration=sandbox"
    set "flags=/DTASKBAR_SANDBOX_TEST"
) else if not "%~1"=="" (
    echo Usage: Build.cmd [sandbox] [output-directory]
    exit /b 2
)
set "output=%~f2"
if not defined output set "output=%~dp0build\%configuration%"
set "source=%~dp0src"

set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto missing
for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.Windows11SDK.26100 -property installationPath`) do set "toolchain=%%i"
if not defined toolchain goto missing

call "%toolchain%\VC\Auxiliary\Build\vcvars64.bat" 10.0.26100.0
if errorlevel 1 exit /b 1
if not defined WindowsSDKVersion exit /b 1

if not exist "%output%\obj" mkdir "%output%\obj"
if not exist "%output%\obj" exit /b 1

pushd "%source%"
rc /nologo /fo "%output%\obj\TaskbarWidth.res" TaskbarWidth.rc
set "resourceResult=%errorlevel%"
popd
if not "%resourceResult%"=="0" exit /b %resourceResult%

cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /LD %flags% /DTASKBAR_DIAGNOSTICS_DLL ^
    /I"%WindowsSdkDir%Include\%WindowsSDKVersion%cppwinrt" ^
    /Fo:"%output%\obj\Explorer.obj" /Fe:"%output%\TaskbarWidthExplorer.dll" ^
    "%source%\TaskbarWidth.cpp" ^
    /link /DEF:"%source%\TaskbarWidthExplorer.def" /IMPLIB:"%output%\obj\TaskbarWidthExplorer.lib" ^
    user32.lib advapi32.lib uuid.lib ole32.lib windowsapp.lib crypt32.lib
if errorlevel 1 exit /b 1

cl /nologo /std:c++17 /EHsc /O2 /MT /W4 %flags% ^
    /Fo:"%output%\obj\App.obj" /Fe:"%output%\TaskbarWidth.exe" ^
    "%source%\TaskbarWidth.cpp" "%output%\obj\TaskbarWidth.res" ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:NO user32.lib advapi32.lib uuid.lib ole32.lib shell32.lib crypt32.lib
exit /b %errorlevel%

:missing
echo Microsoft C++ Build Tools and Windows SDK 26100 are required.
exit /b 1
