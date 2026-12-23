@echo off
setlocal
set "MSB=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe"
set "SDKROOT=C:\Program Files (x86)\Windows Kits\10"

set "WindowsSDK_IncludePath=%SDKROOT%\Include\10.0.26100.0\ucrt\;%SDKROOT%\Include\10.0.26100.0\um\;%SDKROOT%\Include\10.0.26100.0\shared\;%SDKROOT%\Include\10.0.26100.0\winrt"
set "WindowsSDK_LibraryPath_x64=%SDKROOT%\Lib\10.0.26100.0\ucrt\x64\;%SDKROOT%\Lib\10.0.26100.0\um\x64"

"%MSB%" %* ^
  /p:Configuration=Release ^
  /p:SolutionDir=%~dp0 ^
  /p:Platform=x64 ^
  /p:PlatformToolset=v143 ^
  /p:WindowsTargetPlatformVersion=10.0.26100.0 ^
  /p:WindowsSDKInstalled=true ^
  /p:WindowsSDK_Desktop_Support=true ^
  /p:WindowsSDK_UAP_Support=true ^
  /m /v:m /nologo
