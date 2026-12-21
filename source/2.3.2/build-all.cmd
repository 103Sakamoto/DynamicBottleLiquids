@echo off
setlocal
call "C:/Program Files/Microsoft Visual Studio/18/Professional/VC/Auxiliary/Build/vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
cd build
if not "%~1"=="" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "..\prepare-import-library.ps1" -Archive "%~f1"
    if errorlevel 1 exit /b 1
)
if not exist "sdk\FusionFramework.lib" (
    echo Missing build\sdk\FusionFramework.lib. Pass the Fusion Framework 1.0.0 Nexus archive path.
    exit /b 2
)
cl @../compile.rsp /c ../source/desktop/native/src/Renderer.cpp ../source/desktop/native/src/NativeOptics.cpp ../source/desktop/native/src/RegionComposer.cpp ../source/desktop/native/src/Profiles.cpp ../source/desktop/native/src/Simulation.cpp ../source/desktop/native/src/SurfaceWaves.cpp ../source/desktop/native/src/Performance.cpp ../source/desktop/native/src/GodrayShield.cpp ../source/desktop/native/src/ShieldDirect.cpp ../source/desktop/native/src/ShieldHooks.cpp ../source/desktop/native/src/Plugin.cpp ../source/desktop/native/src/Tuning.cpp ../source/desktop/native/src/FusionHost.cpp
if errorlevel 1 exit /b 1
set "core=Renderer.obj NativeOptics.obj RegionComposer.obj Profiles.obj Simulation.obj SurfaceWaves.obj Performance.obj GodrayShield.obj ShieldDirect.obj ShieldHooks.obj Plugin.obj"
link /nologo /DLL /OUT:DynamicBottleLiquids.dll %core% Tuning.obj FusionHost.obj sdk/FusionFramework.lib delayimp.lib /DELAYLOAD:FusionFramework.dll @../link.rsp
if errorlevel 1 exit /b 1
call :build_adapter mf DBL_UI_MF
if errorlevel 1 exit /b 1
call :build_adapter dmui DBL_UI_DMUI
if errorlevel 1 exit /b 1
call :build_adapter none DBL_NO_UI
if errorlevel 1 exit /b 1
cl /nologo /EHsc /std:c++20 /I../source/desktop/native/src ../source/desktop/native/tests/DrinkingSessionTests.cpp /Fe:DrinkingSessionTests.exe
if errorlevel 1 exit /b 1
DrinkingSessionTests.exe
if errorlevel 1 exit /b 1
cl @../compile.rsp /c ../source/desktop/native/tests/StartupProfilesTests.cpp
if errorlevel 1 exit /b 1
link /nologo /OUT:StartupProfilesTests.exe StartupProfilesTests.obj Profiles.obj Simulation.obj SurfaceWaves.obj @../link.rsp
if errorlevel 1 exit /b 1
StartupProfilesTests.exe "../../../release/2.2/fusion-framework-defaults/test-settings"
exit /b %errorlevel%

:build_adapter
if not exist "ui-%~1" mkdir "ui-%~1"
cl @../compile.rsp /D%~2 /c ../source/desktop/native/src/Tuning.cpp /Fo:Tuning-%~1.obj
if errorlevel 1 exit /b 1
cl @../compile.rsp /D%~2 /c ../source/desktop/native/src/OptionalUIHost.cpp /Fo:OptionalUIHost-%~1.obj
if errorlevel 1 exit /b 1
link /nologo /DLL /OUT:"ui-%~1/DynamicBottleLiquids.dll" %core% Tuning-%~1.obj OptionalUIHost-%~1.obj @../link.rsp
exit /b %errorlevel%
