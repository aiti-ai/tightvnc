@echo off
rem Build tvnserver with VS2022 Build Tools.
rem   build.cmd [x64|ARM64] [Release|Debug]
rem Env overrides: MSBUILD, VCVARS, SDKVER.
setlocal
set ARCH=%1
if "%ARCH%"=="" set ARCH=x64
set CONF=%2
if "%CONF%"=="" set CONF=Release
set ROOT=%~dp0
set "PF86=%ProgramFiles(x86)%"
if not defined PF86 set "PF86=C:\Program Files (x86)"

if not defined VSWHERE set "VSWHERE=%PF86%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined MSBUILD for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe 2^>nul`) do set "MSBUILD=%%i"
if not defined VCVARS for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find VC\Auxiliary\Build\vcvarsall.bat 2^>nul`) do set "VCVARS=%%i"
if not defined MSBUILD (echo [ERROR] MSBuild not found ^(set MSBUILD^) & exit /b 1)
if not defined VCVARS (echo [ERROR] vcvarsall.bat not found ^(set VCVARS^) & exit /b 1)
if not defined SDKVER for /f "delims=" %%d in ('dir /b /ad "%PF86%\Windows Kits\10\Include" 2^>nul ^| findstr /r "^10\." ^| sort /r') do if not defined SDKVER set "SDKVER=%%d"

rem Cross toolchain: an x64 host targeting ARM64 is amd64_arm64.
set VCARCH=%ARCH%
if /i "%ARCH%"=="ARM64" set VCARCH=amd64_arm64

call "%VCVARS%" %VCARCH% >nul 2>&1
if errorlevel 1 goto :vcvars_fail

echo === Building tvnserver (%CONF%^|%ARCH%) ===
"%MSBUILD%" "%ROOT%tvnserver\tvnserver.vcxproj" /m /t:Build /p:SolutionDir=%ROOT% /p:Configuration=%CONF% /p:Platform=%ARCH% /p:PlatformToolset=v143 /p:WindowsTargetPlatformVersion=%SDKVER% /p:UseEnv=true /p:WindowsSDKInstalled=true /p:WindowsSDK_UAP_Support=true /p:WindowsSDK_Desktop_Support=true /nologo /v:m
if errorlevel 1 goto :tvnserver_fail

echo === DONE: %ROOT%%ARCH%\%CONF%\tvnserver.exe ===
goto :eof

:vcvars_fail
echo [ERROR] vcvarsall.bat %VCARCH% failed (is the ARM64 toolset installed?)
exit /b 1
:tvnserver_fail
echo [ERROR] tvnserver build failed
exit /b 1
