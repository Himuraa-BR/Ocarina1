#!/usr/bin/env python3
"""Uso:  python3 build.py sua_rom.nes [--no-sdl] [--out nome]
Gera o codigo nativo a partir da SUA ROM e compila o executavel em build/."""
import argparse, os, shlex, shutil, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument('rom', nargs='?')
ap.add_argument('--win32', action='store_true', help='exe portatil para Windows (sem SDL, sem DLLs)')
ap.add_argument('--no-sdl', action='store_true', help='backend sem janela (testes)')
ap.add_argument('--out', default='ocarina1')
ap.add_argument('--extra', help='blocos extras (saida de --trace-missing)')
a = ap.parse_args()
os.makedirs(os.path.join(here, 'build'), exist_ok=True)
gen = os.path.join(here, 'build', 'generated.c')
cmd = [sys.executable, os.path.join(here, 'tools', 'recomp.py'), '-o', gen]
if a.rom: cmd.insert(2, a.rom)
if a.extra: cmd += ['--extra', a.extra]
subprocess.check_call(cmd)
if os.environ.get('CC'): cc = shlex.split(os.environ['CC'])
else:
    names = ['x86_64-w64-mingw32-gcc', 'gcc', 'clang'] if (a.win32 and os.name != 'nt') else ['gcc', 'clang', 'cc']
    found = next((n for n in names if shutil.which(n)), None)
    if not found: sys.exit('Nenhum compilador C encontrado (instale gcc/clang, ou use CC="zig cc -target x86_64-windows-gnu").')
    cc = [found]
src = [os.path.join(here, 'src', f) for f in ('core.c', 'ppu.c', 'apu.c', 'gfx.c')] + [gen]
flags = ['-O2', '-w', '-I' + os.path.join(here, 'src')]
libs = ['-lm']
if a.win32:
    src.append(os.path.join(here, 'src', 'platform_win32.c'))
    flags += ['-static', '-mwindows']
    libs = ['-lgdi32', '-luser32', '-lwinmm', '-lcomdlg32', '-lm']
elif a.no_sdl:
    src.append(os.path.join(here, 'src', 'platform_headless.c'))
else:
    src.append(os.path.join(here, 'src', 'platform_sdl.c'))
    for tool in (['sdl2-config'],):
        if shutil.which(tool[0]):
            flags += subprocess.check_output([tool[0], '--cflags']).decode().split()
            libs = subprocess.check_output([tool[0], '--libs']).decode().split() + libs
            break
    else:
        flags += ['-I/usr/include/SDL2']; libs = ['-lSDL2'] + libs
exe = os.path.join(here, 'build', a.out + ('.exe' if (os.name == 'nt' or a.win32) else ''))
subprocess.check_call([*cc, *flags, *src, '-o', exe, *libs])
print('Pronto:', exe)
