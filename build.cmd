@echo off
rem Preklad pres MSVC (spoustet z "x64 Native Tools" nebo "x64_arm64 Cross Tools" prikazove radky).
rem NVAPI = slozka s hlavickami z https://github.com/NVIDIA/nvapi (vychozi nvapi)
if "%NVAPI%"=="" set NVAPI=nvapi
rc /nologo /I res /fo app.res res\app.rc || exit /b 1
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /I "%NVAPI%" src\main.cpp app.res ^
  /Fe:NvTray.exe /link /SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup /MANIFEST:NO ^
  user32.lib advapi32.lib gdi32.lib shlwapi.lib comdlg32.lib shell32.lib winhttp.lib dxgi.lib ole32.lib uuid.lib dwmapi.lib uxtheme.lib pdh.lib version.lib netapi32.lib windowscodecs.lib || exit /b 1
del app.res main.obj
