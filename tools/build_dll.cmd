@echo off
setlocal
set VS=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
cd /d "%~dp0.."
if not exist build\obj mkdir build\obj
if not exist build\plugin mkdir build\plugin
cl /nologo /W3 /O2 /MT /utf-8 /LD /Fobuild\obj\ src\clawcn.c /Fe:build\plugin\clawcn.dll /link /IMPLIB:build\obj\clawcn.lib user32.lib gdi32.lib winmm.lib || exit /b 1
if exist src\test_harness.c cl /nologo /W3 /O2 /MT /utf-8 /Fobuild\obj\ src\test_harness.c /Fe:build\test_harness.exe /link user32.lib gdi32.lib winmm.lib || exit /b 1
cl /nologo /W3 /O2 /MT /utf-8 /Fobuild\obj\ tests\plugin_host.c /Fe:build\plugin_host.exe /link user32.lib || exit /b 1
cl /nologo /W3 /O2 /MT /utf-8 /Fobuild\obj\ tests\dialog_test.c /Fe:build\dialog_test.exe /link /BASE:0x20000000 /DYNAMICBASE:NO /FIXED user32.lib gdi32.lib || exit /b 1
