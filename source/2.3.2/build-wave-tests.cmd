@echo off
setlocal
call "C:/Program Files/Microsoft Visual Studio/18/Professional/VC/Auxiliary/Build/vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0build"
cl @../compile.rsp /c ../WaveSettlingTests.cpp
if errorlevel 1 exit /b 1
link /nologo /OUT:WaveSettlingTests.exe WaveSettlingTests.obj Profiles.obj Simulation.obj SurfaceWaves.obj @../link.rsp
exit /b %errorlevel%
