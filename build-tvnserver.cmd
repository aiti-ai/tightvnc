@echo off
rem Build one project with MSBuild, e.g.
rem   build-tvnserver.cmd tvnserver\tvnserver.vcxproj
rem Env overrides: MSBUILD, SDKROOT, SDKVER.
setlocal
set ROOT=%~dp0
set "PF86=%PF86%"
if not defined PF86 set "PF86=C:\Program Files (x86)"

if not defined VSWHERE set "VSWHERE=%PF86%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined MSBUILD for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe 2^>nul`) do set "MSBUILD=%%i"
if not defined MSBUILD (echo [ERROR] MSBuild not found ^(set MSBUILD^) & exit /b 1)

if not defined SDKROOT set "SDKROOT=%PF86%\Windows Kits\10"
if not defined SDKVER for /f "delims=" %%d in ('dir /b /ad "%SDKROOT%\Include" 2^>nul ^| findstr /r "^10\." ^| sort /r') do if not defined SDKVER set "SDKVER=%%d"

set "WindowsSDK_IncludePath=%SDKROOT%\Include\%SDKVER%\ucrt\;%SDKROOT%\Include\%SDKVER%\um\;%SDKROOT%\Include\%SDKVER%\shared\;%SDKROOT%\Include\%SDKVER%\winrt"
set "WindowsSDK_LibraryPath_x64=%SDKROOT%\Lib\%SDKVER%\ucrt\x64\;%SDKROOT%\Lib\%SDKVER%\um\x64"

"%MSBUILD%" %* ^
  /p:Configuration=Release ^
  /p:SolutionDir=%ROOT% ^
  /p:Platform=x64 ^
  /p:PlatformToolset=v143 ^
  /p:WindowsTargetPlatformVersion=%SDKVER% ^
  /p:WindowsSDKInstalled=true ^
  /p:WindowsSDK_Desktop_Support=true ^
  /p:WindowsSDK_UAP_Support=true ^
  /m /v:m /nologo
