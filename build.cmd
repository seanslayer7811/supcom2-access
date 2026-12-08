@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /LD src\sc2access.cpp /Fobuild\sc2access.obj /Febuild\xinput1_3.dll /link /DEF:src\xinput1_3.def user32.lib ole32.lib psapi.lib /IMPLIB:build\xinput1_3.lib >build\compile.log 2>&1
if errorlevel 1 (type build\compile.log & exit /b 1)
echo Built build\xinput1_3.dll
