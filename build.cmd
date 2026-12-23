@echo off
rem Build tvnserver (x64 Release) with VS2022 Build Tools.
rem   build.cmd [x64] [Release]
rem Env overrides: MSBUILD, VCVARS, SDKVER (defaults are discovered below).
setlocal
set ARCH=%1
if "%ARCH%"=="" set ARCH=x64
set CONF=%2
if "%CONF%"=="" set CONF=Release

set ROOT=%~dp0
set "PF86=%PF86%"
if not defined PF86 set "PF86=C:\Program Files (x86)"

rem Locate MSBuild / vcvars through vswhere so the script works on any VS2022
rem install layout (Build Tools, Community, Enterprise, GitHub runners).
if not defined VSWHERE set "VSWHERE=%PF86%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined MSBUILD for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe 2^>nul`) do set "MSBUILD=%%i"
if not defined VCVARS for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find VC\Auxiliary\Build\vcvarsall.bat 2^>nul`) do set "VCVARS=%%i"
if not defined MSBUILD (echo [ERROR] MSBuild not found ^(set MSBUILD^) & exit /b 1)
if not defined VCVARS (echo [ERROR] vcvarsall.bat not found ^(set VCVARS^) & exit /b 1)

rem Highest installed Windows 10/11 SDK unless SDKVER is given explicitly.
if not defined SDKVER for /f "delims=" %%d in ('dir /b /ad "%PF86%\Windows Kits\10\Include" 2^>nul ^| findstr /r "^10\." ^| sort /r') do if not defined SDKVER set "SDKVER=%%d"

call "%VCVARS%" %ARCH% >nul 2>&1
if errorlevel 1 goto :vcvars_fail

echo === Building libjpeg (%CONF%^|%ARCH%) ===
"%MSBUILD%" "%ROOT%libjpeg\libjpeg.vcxproj" /m /t:Build /p:Configuration=%CONF% /p:Platform=%ARCH% /p:PlatformToolset=v143 /p:WindowsTargetPlatformVersion=%SDKVER% /p:UseEnv=true /p:WindowsSDKInstalled=true /p:WindowsSDK_UAP_Support=true /p:WindowsSDK_Desktop_Support=true /nologo /v:m
if errorlevel 1 goto :jpeg_fail

if "%ARCH%"=="x64" set JPEG_SRC=%ROOT%libjpeg\x64\%CONF%\libjpeg.lib
if "%ARCH%"=="x64" set JPEG_DST=%ROOT%libjpeg-turbo\jpeg-static-64.lib
if not "%ARCH%"=="x64" set JPEG_SRC=%ROOT%libjpeg\%CONF%\libjpeg.lib
if not "%ARCH%"=="x64" set JPEG_DST=%ROOT%libjpeg-turbo\jpeg-static.lib

if exist "%JPEG_SRC%" (copy /y "%JPEG_SRC%" "%JPEG_DST%" >nul) else goto :jpeg_missing
echo [OK] copied %JPEG_SRC% to %JPEG_DST%

echo === Building tvnserver (%CONF%^|%ARCH%) ===
"%MSBUILD%" "%ROOT%tvnserver\tvnserver.vcxproj" /m /t:Build /p:SolutionDir=%ROOT% /p:Configuration=%CONF% /p:Platform=%ARCH% /p:PlatformToolset=v143 /p:WindowsTargetPlatformVersion=%SDKVER% /p:UseEnv=true /p:WindowsSDKInstalled=true /p:WindowsSDK_UAP_Support=true /p:WindowsSDK_Desktop_Support=true /nologo /v:m
if errorlevel 1 goto :tvnserver_fail

echo === DONE: %ROOT%x64\%CONF%\tvnserver.exe ===
goto :eof

:vcvars_fail
echo [ERROR] vcvarsall.bat failed
exit /b 1
:jpeg_fail
echo [ERROR] libjpeg build failed
exit /b 1
:jpeg_missing
echo [ERROR] %JPEG_SRC% not found
exit /b 1
:tvnserver_fail
echo [ERROR] tvnserver build failed
exit /b 1
