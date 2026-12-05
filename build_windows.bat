@echo off
setlocal
rem  Gera um .exe PORTATIL para Windows 10/11 (sem DLLs, sem instalador).
rem  Precisa de Python 3 e de um compilador: MSYS2/MinGW-w64 (gcc), w64devkit, ou zig.
rem    Exemplo com zig:  set CC=zig cc -target x86_64-windows-gnu
rem
rem  build_windows.bat               -> ocarina1.exe  (generico: abre QUALQUER ROM; pode distribuir)
rem  build_windows.bat sua_rom.nes   -> ocarina1.exe (codigo nativo da SUA rom; so uso pessoal)
if "%~1"=="" (
  python build.py --win32 --out ocarina1
) else (
  python build.py "%~1" --win32 --out ocarina1
)
if errorlevel 1 (echo Falhou. & exit /b 1)
echo.
echo Pronto. O .exe esta na pasta build\
echo Arraste a ROM .nes para cima do .exe, ou de duplo clique e escolha a ROM.
