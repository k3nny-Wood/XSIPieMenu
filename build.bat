@echo off
setlocal
cd /d "%~dp0"
rem Builds build\pie_test.exe (the behaviour, no Softimage needed) and, when the Softimage SDK is found, the add-on in workgroup\Addons\XsiPieMenu.
rem XSISDK_ROOT may point at another Softimage SDK; the default is Softimage 2015 SP2.
if not defined XSISDK_ROOT set "XSISDK_ROOT=C:\Program Files\Autodesk\Softimage 2015 SP2\XSISDK"
where cl >nul 2>nul || call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if not exist build\test mkdir build\test
if not exist build\plugin mkdir build\plugin
if not defined PLUGDIR set "PLUGDIR=workgroup\Addons\XsiPieMenu\Application\Plugins"
if not exist "%PLUGDIR%" mkdir "%PLUGDIR%"

cl /nologo /W4 /EHsc /std:c++17 /O2 /MD /wd4100 /I src /Fo:build\test\ src\pie_test.cpp src\pie.cpp /Fe:build\pie_test.exe /link user32.lib gdiplus.lib gdi32.lib
if errorlevel 1 goto fail

if not exist "%XSISDK_ROOT%\include\xsi_application.h" (
  echo Softimage SDK not found at "%XSISDK_ROOT%": the add-on was not built.
  goto fail
)
cl /nologo /W3 /EHsc /std:c++17 /O2 /MD /LD /D_WINDOWS /DWIN64 /D_CRT_SECURE_NO_WARNINGS /I src /I "%XSISDK_ROOT%\include" /Fo:build\plugin\ src\plugin.cpp src\pie.cpp src\editor.cpp /Fe:"%PLUGDIR%\XsiPieMenu.64.dll" /link /IMPLIB:build\plugin\XsiPieMenu.lib /LIBPATH:"%XSISDK_ROOT%\lib\nt-x86-64" sicppsdk.lib sicoresdk.lib user32.lib gdi32.lib gdiplus.lib shell32.lib comdlg32.lib
if errorlevel 1 goto fail
echo Built: build\pie_test.exe and %PLUGDIR%\XsiPieMenu.64.dll
exit /b 0
:fail
echo Build failed
exit /b 1
