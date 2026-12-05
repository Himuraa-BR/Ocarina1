#!/usr/bin/env python3
"""Gera uma ROM de teste ORIGINAL (MMC1, 64KB, CHR-RAM) para validar o runtime:
troca de bancos, escrita em CHR-RAM/nametable, scroll por NMI e som no pulso 1."""
import sys

LABELS = {}
class Asm:
    def __init__(self, base): self.base = base; self.c = bytearray(); self.fix = []
    def L(self, n): LABELS[n] = self.base + len(self.c)
    def b(self, *x): self.c.extend(x)
    def i(self, op, v): self.b(op, v)
    def a(self, op, addr): self.b(op, addr & 255, addr >> 8)
    def al(self, op, lab): self.fix.append((len(self.c) + 1, lab, 'a')); self.b(op, 0, 0)
    def rel(self, op, lab): self.fix.append((len(self.c) + 1, lab, 'r')); self.b(op, 0)
    def resolve(self):
        for pos, lab, k in self.fix:
            t = LABELS[lab]
            if k == 'a': self.c[pos] = t & 255; self.c[pos + 1] = t >> 8
            else: self.c[pos] = (t - (self.base + pos + 1)) & 255
    # instrucoes usadas
    def lda_i(s, v): s.i(0xA9, v)
    def ldx_i(s, v): s.i(0xA2, v)
    def ldy_i(s, v): s.i(0xA0, v)
    def and_i(s, v): s.i(0x29, v)
    def cpx_i(s, v): s.i(0xE0, v)
    def sta(s, ad): s.a(0x8D, ad)
    def lda(s, ad): s.a(0xAD, ad)
    def bit(s, ad): s.a(0x2C, ad)
    def lda_x(s, lab): s.al(0xBD, lab)
    def bne(s, l): s.rel(0xD0, l)
    def bpl(s, l): s.rel(0x10, l)
    def jmp(s, l): s.al(0x4C, l)
    def jsr(s, l): s.al(0x20, l)

def mmc1_write(s, addr, val):
    for k in range(5):
        s.lda_i((val >> k) & 1); s.sta(addr)

# ---------------- banco 1 ($8000): tiles para a CHR-RAM
b1 = Asm(0x8000)
b1.L('bank1_tiles')
b1.lda_i(0); b1.sta(0x2006); b1.sta(0x2006)
b1.ldx_i(0)
b1.L('t_loop'); b1.lda_x('tiles'); b1.sta(0x2007); b1.b(0xE8); b1.cpx_i(64); b1.bne('t_loop')
b1.b(0x60)
b1.L('tiles')
b1.c += bytes([0] * 16)                                   # tile 0: vazio
b1.c += bytes([0xFF] * 8 + [0] * 8)                       # tile 1: cor 1
b1.c += bytes([0xAA, 0x55] * 4 + [0] * 8)                 # tile 2: xadrez cor 1
b1.c += bytes([0xFF] * 8 + [0xFF] * 8)                    # tile 3: cor 3

# ---------------- banco 2 ($8000): preenche a nametable
b2 = Asm(0x8000)
b2.L('bank2_map')
b2.lda_i(0x20); b2.sta(0x2006); b2.lda_i(0); b2.sta(0x2006)
b2.ldy_i(4)
b2.L('outer'); b2.ldx_i(0)
b2.L('inner'); b2.b(0x8A); b2.and_i(3); b2.sta(0x2007); b2.b(0xE8); b2.bne('inner')
b2.b(0x88); b2.bne('outer')                               # DEY; BNE
b2.b(0x60)

# ---------------- banco fixo ($C000)
fx = Asm(0xC000)
fx.L('reset')
fx.b(0x78, 0xD8); fx.ldx_i(0xFF); fx.b(0x9A)              # SEI CLD LDX #FF TXS
fx.lda_i(0); fx.sta(0x2000); fx.sta(0x2001)
fx.L('w1'); fx.bit(0x2002); fx.bpl('w1')
fx.L('w2'); fx.bit(0x2002); fx.bpl('w2')
mmc1_write(fx, 0x8000, 0x0E)
mmc1_write(fx, 0xE000, 1); fx.jsr('bank1_tiles')
mmc1_write(fx, 0xE000, 2); fx.jsr('bank2_map')
fx.lda_i(0x3F); fx.sta(0x2006); fx.lda_i(0); fx.sta(0x2006)
fx.ldx_i(0)
fx.L('pal'); fx.lda_x('paldata'); fx.sta(0x2007); fx.b(0xE8); fx.cpx_i(8); fx.bne('pal')
fx.lda_i(1); fx.sta(0x4015); fx.lda_i(0xBF); fx.sta(0x4000); fx.lda_i(0xFD); fx.sta(0x4002); fx.lda_i(0x08); fx.sta(0x4003)
fx.lda_i(0); fx.b(0x85, 0)                                # STA $00
fx.lda_i(0x80); fx.sta(0x2000)
fx.lda_i(0x0A); fx.sta(0x2001)
fx.L('main'); fx.jmp('main')
fx.L('nmi')
fx.b(0x48, 0xE6, 0x00, 0xA5, 0x00); fx.sta(0x2005); fx.lda_i(0); fx.sta(0x2005); fx.b(0x68, 0x40)
fx.L('paldata')
fx.c += bytes([0x0F, 0x16, 0x2A, 0x30, 0x0F, 0x11, 0x21, 0x31])

for s in (b1, b2, fx): s.resolve()
def bank(s, size=0x4000):
    out = bytes(s.c); assert len(out) < size - 6
    return out + bytes(size - len(out))
last = bytearray(bank(fx))
nmi, rst = LABELS['nmi'], LABELS['reset']
last[0x3FFA:0x3FFC] = bytes([nmi & 255, nmi >> 8]); last[0x3FFC:0x3FFE] = bytes([rst & 255, rst >> 8])
last[0x3FFE:0x4000] = bytes([rst & 255, rst >> 8])
rom = b'NES\x1a' + bytes([4, 0, 0x10, 0]) + bytes(8) + bytes(0x4000) + bank(b1) + bank(b2) + bytes(last)
open(sys.argv[1] if len(sys.argv) > 1 else 'build/test.nes', 'wb').write(rom)
print('ROM de teste gerada,', len(rom), 'bytes')
