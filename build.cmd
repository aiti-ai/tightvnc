@echo off
setlocal
set ARCH=%1
if "%ARCH%"=="" set ARCH=x64
set CONF=%2
if "%CONF%"=="" set CONF=Release

set ROOT=%~dp0
set MSBUILD=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe
set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat
set SDKVER=10.0.26100.0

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

echo === DONE ===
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
