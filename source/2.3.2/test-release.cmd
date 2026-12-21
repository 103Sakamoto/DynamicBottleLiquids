@echo off
setlocal
call "C:/Program Files/Microsoft Visual Studio/18/Professional/VC/Auxiliary/Build/vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0build"
cl @../compile.rsp /c ../ReleaseSmokeTests.cpp ../source/desktop/RuntimeCompatibilityTests.cpp ../source/desktop/ShieldTests.cpp ../../../release/2.2/ViewTests.cpp
if errorlevel 1 exit /b 1
cl /nologo /EHsc /std:c++20 /DNOMINMAX /I../source/desktop/native/src ../source/desktop/UpscalingComposeTests.cpp /Fo:UpscalingComposeTests.obj /Fe:UpscalingComposeTests.exe d3d11.lib d3dcompiler.lib
if errorlevel 1 exit /b 1
link /nologo /OUT:ReleaseSmokeTests.exe ReleaseSmokeTests.obj NativeOptics.obj RegionComposer.obj Performance.obj Profiles.obj Simulation.obj SurfaceWaves.obj @../link.rsp
if errorlevel 1 exit /b 1
link /nologo /OUT:RuntimeCompatibilityTests.exe RuntimeCompatibilityTests.obj @../link.rsp
if errorlevel 1 exit /b 1
link /nologo /OUT:ShieldStateTests.exe ShieldTests.obj GodrayShield.obj Simulation.obj SurfaceWaves.obj @../link.rsp
if errorlevel 1 exit /b 1
link /nologo /OUT:ViewTests.exe ViewTests.obj NativeOptics.obj RegionComposer.obj Performance.obj Simulation.obj SurfaceWaves.obj @../link.rsp
if errorlevel 1 exit /b 1
RuntimeCompatibilityTests.exe
if errorlevel 1 exit /b 1
ViewTests.exe
if errorlevel 1 exit /b 1
ShieldStateTests.exe shaders
if errorlevel 1 exit /b 1
UpscalingComposeTests.exe shaders
exit /b %errorlevel%
