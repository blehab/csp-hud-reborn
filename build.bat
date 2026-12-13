@echo off
rem Builds bin\csphud.dll (x86, static CRT) and bin\csphud.exe (the DLL embedded; the only file users need).
setlocal
set ROOT=%~dp0
if not exist "%ROOT%bin" mkdir "%ROOT%bin"
if not exist "%ROOT%obj" mkdir "%ROOT%obj"

rem find the newest Visual Studio / Build Tools with the C++ x86 tools (works locally and on GitHub runners)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find Common7\Tools\VsDevCmd.bat > "%ROOT%obj\vsdevcmd.txt"
set VSDEV=
set /p VSDEV=<"%ROOT%obj\vsdevcmd.txt"
if not defined VSDEV goto novs
call "%VSDEV%" -arch=x86 -host_arch=x64 >nul || exit /b 1

cl /nologo /std:c++17 /O2 /MT /W4 /EHsc /LD /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fo"%ROOT%obj\\" /Fe"%ROOT%bin\csphud.dll" ^
   "%ROOT%src\hud.cpp" "%ROOT%src\msgs.cpp" "%ROOT%src\bars.cpp" "%ROOT%src\draw.cpp" "%ROOT%src\topbar.cpp" "%ROOT%src\cmds.cpp" "%ROOT%src\specbars.cpp" "%ROOT%src\spectate.cpp" "%ROOT%src\radar.cpp" ^
   /link /NOLOGO user32.lib gdi32.lib opengl32.lib ole32.lib windowscodecs.lib || exit /b 1

rem flags travel inside the exe as one zip
powershell -NoProfile -Command "Compress-Archive -Path '%ROOT%assets\flags\*.png' -DestinationPath '%ROOT%obj\flags.zip' -Force" || exit /b 1

rem the one file to ship: csphud.exe with csphud.dll and the flags embedded
"%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe" -nologo -platform:x86 -out:"%ROOT%bin\csphud.exe" ^
   -r:System.IO.Compression.dll -r:System.IO.Compression.FileSystem.dll ^
   -resource:"%ROOT%bin\csphud.dll",csphud.dll -resource:"%ROOT%obj\flags.zip",flags.zip "%ROOT%launcher\launcher.cs" || exit /b 1
echo Build OK: %ROOT%bin\csphud.exe
exit /b 0

:novs
echo Visual Studio or Build Tools with the C++ x86 tools not found (vswhere: "%VSWHERE%")
exit /b 1
