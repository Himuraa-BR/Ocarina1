#!/usr/bin/env python3
"""Recompilador estatico 6502 -> C para ROMs de NES (NROM / MMC1).

Le a PRG-ROM da *sua* ROM e gera build/generated.c com:
  * um interpretador de 1 instrucao (step) para qualquer endereco;
  * uma funcao C nativa para cada bloco de codigo descoberto por analise de fluxo.
O runtime usa o codigo nativo quando conhece o bloco e cai no interpretador
quando nao conhece (saltos indiretos, codigo em RAM...), entao o resultado e
sempre correto.

O arquivo gerado deriva da sua ROM: use so na sua maquina, nao distribua.
"""
import sys, argparse

# ---------------------------------------------------------------- opcodes
def build_table():
    T = {}
    g1 = ['ORA', 'AND', 'EOR', 'ADC', 'STA', 'LDA', 'CMP', 'SBC']
    m1 = ['indx', 'zp', 'imm', 'abs', 'indy', 'zpx', 'absy', 'absx']
    for a, mn in enumerate(g1):
        for b, m in enumerate(m1):
            if mn == 'STA' and m == 'imm':
                continue
            T[a << 5 | b << 2 | 1] = (mn, m)
    g2 = ['ASL', 'ROL', 'LSR', 'ROR', 'STX', 'LDX', 'DEC', 'INC']
    for a, mn in enumerate(g2):
        modes = {1: 'zp', 3: 'abs', 5: 'zpx', 7: 'absx'}
        if mn == 'STX':
            modes = {1: 'zp', 3: 'abs', 5: 'zpy'}
        elif mn == 'LDX':
            modes = {0: 'imm', 1: 'zp', 3: 'abs', 5: 'zpy', 7: 'absy'}
        elif mn in ('ASL', 'ROL', 'LSR', 'ROR'):
            modes[2] = 'acc'
        for b, m in modes.items():
            T[a << 5 | b << 2 | 2] = (mn, m)
    g0 = {1: ('BIT', {1: 'zp', 3: 'abs'}), 2: ('JMP', {3: 'abs'}), 3: ('JMPI', {3: 'ind'}),
          4: ('STY', {1: 'zp', 3: 'abs', 5: 'zpx'}),
          5: ('LDY', {0: 'imm', 1: 'zp', 3: 'abs', 5: 'zpx', 7: 'absx'}),
          6: ('CPY', {0: 'imm', 1: 'zp', 3: 'abs'}), 7: ('CPX', {0: 'imm', 1: 'zp', 3: 'abs'})}
    for a, (mn, modes) in g0.items():
        for b, m in modes.items():
            T[a << 5 | b << 2] = (mn, m)
    for op, mn in {0x10: 'BPL', 0x30: 'BMI', 0x50: 'BVC', 0x70: 'BVS',
                   0x90: 'BCC', 0xB0: 'BCS', 0xD0: 'BNE', 0xF0: 'BEQ'}.items():
        T[op] = (mn, 'rel')
    T[0x20] = ('JSR', 'abs')
    for op, mn in {0x00: 'BRK', 0x40: 'RTI', 0x60: 'RTS', 0x08: 'PHP', 0x28: 'PLP', 0x48: 'PHA',
                   0x68: 'PLA', 0x88: 'DEY', 0xA8: 'TAY', 0xC8: 'INY', 0xE8: 'INX', 0x18: 'CLC',
                   0x38: 'SEC', 0x58: 'CLI', 0x78: 'SEI', 0x98: 'TYA', 0xB8: 'CLV', 0xD8: 'CLD',
                   0xF8: 'SED', 0x8A: 'TXA', 0x9A: 'TXS', 0xAA: 'TAX', 0xBA: 'TSX', 0xCA: 'DEX',
                   0xEA: 'NOP'}.items():
        T[op] = (mn, 'imp')
    return T

TABLE = build_table()
LEN = {'imp': 1, 'acc': 1, 'imm': 2, 'zp': 2, 'zpx': 2, 'zpy': 2, 'indx': 2, 'indy': 2, 'rel': 2,
       'abs': 3, 'absx': 3, 'absy': 3, 'ind': 3}

READ = {'ORA': 'A|=m;nz(A);', 'AND': 'A&=m;nz(A);', 'EOR': 'A^=m;nz(A);', 'ADC': 'adc(m);',
        'SBC': 'sbc(m);', 'CMP': 'cmp(A,m);', 'LDA': 'A=m;nz(A);', 'LDX': 'X=m;nz(X);',
        'LDY': 'Y=m;nz(Y);', 'BIT': 'bit(m);', 'CPX': 'cmp(X,m);', 'CPY': 'cmp(Y,m);'}
STORE = {'STA': 'A', 'STX': 'X', 'STY': 'Y'}
RMW = {'ASL': 'asl', 'ROL': 'rol', 'LSR': 'lsr', 'ROR': 'ror'}
BR = {'BPL': '!fN', 'BMI': 'fN', 'BVC': '!fV', 'BVS': 'fV', 'BCC': '!fC', 'BCS': 'fC',
      'BNE': '!fZ', 'BEQ': 'fZ'}
IMP = {'PHP': 'push(getP(1));', 'PLP': 'setP(pull());', 'PHA': 'push(A);', 'PLA': 'A=pull();nz(A);',
       'DEY': 'Y--;nz(Y);', 'INY': 'Y++;nz(Y);', 'INX': 'X++;nz(X);', 'DEX': 'X--;nz(X);',
       'TAY': 'Y=A;nz(Y);', 'TAX': 'X=A;nz(X);', 'TXA': 'A=X;nz(A);', 'TYA': 'A=Y;nz(A);',
       'TSX': 'X=S;nz(X);', 'TXS': 'S=X;', 'CLC': 'fC=0;', 'SEC': 'fC=1;', 'CLI': 'fI=0;',
       'SEI': 'fI=1;', 'CLV': 'fV=0;', 'CLD': 'fD=0;', 'SED': 'fD=1;', 'NOP': ''}

def cycles(mn, mode):
    if mn in READ:
        return {'imm': 2, 'zp': 3, 'zpx': 4, 'zpy': 4, 'abs': 4, 'absx': 4, 'absy': 4, 'indx': 6, 'indy': 5}[mode]
    if mn in STORE:
        return {'zp': 3, 'zpx': 4, 'zpy': 4, 'abs': 4, 'absx': 5, 'absy': 5, 'indx': 6, 'indy': 6}[mode]
    if mn in RMW or mn in ('INC', 'DEC'):
        return {'acc': 2, 'zp': 5, 'zpx': 6, 'abs': 6, 'absx': 7}[mode]
    return {'JMP': 3, 'JMPI': 5, 'JSR': 6, 'RTS': 6, 'RTI': 6, 'BRK': 7, 'PHP': 3, 'PHA': 3,
            'PLA': 4, 'PLP': 4}.get(mn, 2)

def ea_code(mode, b, w, penalty):
    if mode == 'zp':   return f'ea={b};'
    if mode == 'zpx':  return f'ea=(u8)({b}+X);'
    if mode == 'zpy':  return f'ea=(u8)({b}+Y);'
    if mode == 'abs':  return f'ea={w};'
    if mode in ('absx', 'absy'):
        r = 'X' if mode == 'absx' else 'Y'
        s = f'ea=(u16)({w}+{r});'
        if penalty: s += f'cyc+=(((ea^({w}))&0xFF00)!=0);'
        return s
    if mode == 'indx': return f'ea=rd16zp((u8)({b}+X));'
    if mode == 'indy':
        s = f'bs=rd16zp({b});ea=(u16)(bs+Y);'
        if penalty: s += 'cyc+=(((ea^bs)&0xFF00)!=0);'
        return s
    return ''

def gen(mn, mode, c):
    """Codigo C de uma instrucao. Instrucoes de fluxo terminam com 'return'."""
    b, w, pc, tgt, px = c['b'], c['w'], c['pc'], c['tgt'], c['px']
    code = f'cyc+={cycles(mn, mode)};'
    if mode == 'rel':
        return code + f'if({BR[mn]}){{cyc+=1+{px};return {tgt};}}'
    if mn == 'JMP':  return code + f'return {w};'
    if mn == 'JMPI':
        return code + f'{{u16 p={w};return (u16)(rd(p)|(rd((u16)((p&0xFF00)|((p+1)&0xFF)))<<8));}}'
    if mn == 'JSR':  return code + f'push16((u16)({pc}+2));return {w};'
    if mn == 'RTS':  return code + 'return (u16)(pull16()+1);'
    if mn == 'RTI':  return code + 'setP(pull());return pull16();'
    if mn == 'BRK':  return code + f'push16((u16)({pc}+2));push(getP(1));fI=1;return rd16(0xFFFE);'
    if mn in IMP:    return code + IMP[mn]
    body = '{u16 ea=0,bs=0;u8 m,v;(void)ea;(void)bs;(void)m;(void)v;'
    if mn in READ:
        if mode == 'imm': body += f'm={b};'
        else: body += ea_code(mode, b, w, True) + 'm=rd(ea);'
        body += READ[mn]
    elif mn in STORE:
        body += ea_code(mode, b, w, False) + f'wr(ea,{STORE[mn]});'
    elif mn in RMW:
        if mode == 'acc': body += f'A={RMW[mn]}(A);'
        else: body += ea_code(mode, b, w, False) + f'v=rd(ea);v={RMW[mn]}(v);wr(ea,v);'
    elif mn in ('INC', 'DEC'):
        op = '+' if mn == 'INC' else '-'
        body += ea_code(mode, b, w, False) + f'v=(u8)(rd(ea){op}1);nz(v);wr(ea,v);'
    else:
        raise SystemExit('mnemonico sem gerador: ' + mn)
    return code + body + '}'

# ---------------------------------------------------------------- analise
class Rom:
    def __init__(self, path):
        d = open(path, 'rb').read()
        if d[:4] != b'NES\x1a':
            raise SystemExit('Arquivo nao e uma ROM iNES.')
        self.mapper = (d[6] >> 4) | (d[7] & 0xF0)
        if self.mapper not in (0, 1):
            raise SystemExit(f'Mapper {self.mapper} nao suportado (so NROM e MMC1).')
        off = 16 + (512 if d[6] & 4 else 0)
        self.prg = d[off: off + d[4] * 0x4000]
        self.nb = d[4]

def fnv1a(data):
    h = 2166136261
    for x in data:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h

def bank_base(rom, b):
    return 0xC000 if b == rom.nb - 1 else 0x8000

def decode(rom, b, addr):
    """Decodifica a instrucao em (banco b, endereco addr). None se invalida/fora do banco."""
    base = bank_base(rom, b)
    o = addr - base
    if o < 0 or o >= 0x4000:
        return None
    op = rom.prg[b * 0x4000 + o]
    if op not in TABLE:
        return None
    mn, mode = TABLE[op]
    n = LEN[mode]
    if o + n > 0x4000:
        return None
    ops = rom.prg[b * 0x4000 + o + 1: b * 0x4000 + o + n]
    return op, mn, mode, n, ops

TERM = {'JMP', 'JMPI', 'RTS', 'RTI', 'BRK', 'JSR'}

def discover(rom, extra):
    last = rom.nb - 1
    sw = [b for b in range(rom.nb) if b != last]
    leaders = set()
    work = []

    def add(b, a):
        if (b, a) in leaders:
            return
        if decode(rom, b, a) is None:
            return
        leaders.add((b, a)); work.append((b, a))

    def add_target(b, a):
        if a >= 0xC000 and rom.nb:
            add(last, a)
        elif a >= 0x8000:
            if rom.nb == 1:
                add(0, a | 0xC000 if a < 0xC000 else a)
            for bb in sw:
                add(bb, a)

    vec = rom.prg[last * 0x4000 + 0x3FFA: last * 0x4000 + 0x4000]
    for i in range(3):
        add_target(last, vec[2 * i] | vec[2 * i + 1] << 8)
    for (bk, a) in extra:
        add(bk, a)
    seen = set()
    while work:
        b, a = work.pop()
        while True:
            if (b, a) in seen:
                break
            r = decode(rom, b, a)
            if r is None:
                break
            seen.add((b, a))
            op, mn, mode, n, ops = r
            if mode == 'rel':
                t = (a + 2 + (ops[0] - 256 if ops[0] > 127 else ops[0])) & 0xFFFF
                add(b, t) if bank_base(rom, b) <= t < bank_base(rom, b) + 0x4000 else add_target(b, t)
            elif mn in ('JMP', 'JSR'):
                add_target(b, ops[0] | ops[1] << 8)
                if mn == 'JSR':
                    add(b, (a + 3) & 0xFFFF)
            if mn in TERM:
                break
            a += n
    return leaders

def emit(rom, leaders, out):
    last = rom.nb - 1
    funcs = []
    for (b, a) in sorted(leaders):
        name = f'b{b:02X}_{a:04X}'
        funcs.append((b, a, name))
        out.append(f'static u16 {name}(void){{')
        pc = a
        while True:
            r = decode(rom, b, pc)
            if r is None:
                out.append(f'return 0x{pc:04X};')
                break
            op, mn, mode, n, ops = r
            if pc != a and (b, pc) in leaders:
                out.append(f'return 0x{pc:04X};')
                break
            B = f'(0x{ops[0]:02X})' if ops else '0'
            W = f'(0x{ops[0] | ops[1] << 8:04X})' if len(ops) == 2 else '0'
            tgt = (pc + 2 + (ops[0] - 256 if ops and ops[0] > 127 else (ops[0] if ops else 0))) & 0xFFFF
            px = 1 if mode == 'rel' and ((pc + 2) ^ tgt) & 0xFF00 else 0
            ctx = dict(b=B, w=W, pc=f'(0x{pc:04X})', tgt=f'(0x{tgt:04X})', px=str(px))
            out.append(f'/*{pc:04X}*/' + gen(mn, mode, ctx))
            if mn in TERM:
                break
            nxt = (pc + n) & 0xFFFF
            # escrita absoluta na area do mapper muda o banco: encerra o bloco
            if mn in STORE and mode in ('abs', 'absx', 'absy') and (ops[0] | ops[1] << 8) >= 0x8000:
                out.append(f'return 0x{nxt:04X};')
                break
            pc = nxt
        out.append('}')
    return funcs

def emit_interp(out):
    out.append('u16 step(u16 pc){')
    out.append('u8 op=rd(pc);u8 b=rd((u16)(pc+1));u16 w=(u16)(b|(rd((u16)(pc+2))<<8));(void)b;(void)w;')
    out.append('switch(op){')
    ctx = dict(b='b', w='w', pc='pc', tgt='(u16)(pc+2+(s8)b)',
               px='((((u16)(pc+2)^(u16)(pc+2+(s8)b))&0xFF00)!=0)')
    for op in sorted(TABLE):
        mn, mode = TABLE[op]
        code = gen(mn, mode, ctx)
        flow = mode == 'rel' or mn in TERM
        tail = f'return (u16)(pc+{LEN[mode]});'
        out.append(f'case 0x{op:02X}:{{{code}{tail}}}')
    out.append('default:{static u8 warned[256];if(!warned[op]){warned[op]=1;'
               'fprintf(stderr,"[cpu] opcode nao oficial %02X em %04X (tratado como NOP)\\n",op,pc);}return (u16)(pc+1);}')
    out.append('}}')

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('rom', nargs='?')
    ap.add_argument('-o', '--out', default='build/generated.c')
    ap.add_argument('--extra', help='arquivo gerado por --trace-missing (blocos descobertos em execucao)')
    a = ap.parse_args()
    out = ['#include "nes.h"', '']
    funcs = []
    if a.rom:
        rom = Rom(a.rom)
        extra = []
        if a.extra:
            for line in open(a.extra):
                p = line.split()
                if len(p) == 2:
                    extra.append((int(p[0]), int(p[1], 16)))
        leaders = discover(rom, extra)
        body = []
        funcs = emit(rom, leaders, body)
        size, h = len(rom.prg), fnv1a(rom.prg)
        out += body
        print(f'[recomp] {rom.nb} bancos de PRG, {len(funcs)} blocos nativos gerados', file=sys.stderr)
    else:
        size, h = 0, 0
    out.append(f'const u32 PRG_SIZE={size}u, PRG_HASH=0x{h:08X}u;')
    if funcs:
        out.append(f'const blockfn blk_fn[{size}]={{')
        out += [f'[0x{b * 0x4000 + (a & 0x3FFF):X}]={n},' for b, a, n in funcs]
        out.append('};')
        out.append(f'const u16 blk_pc[{size}]={{')
        out += [f'[0x{b * 0x4000 + (a & 0x3FFF):X}]=0x{a:04X},' for b, a, n in funcs]
        out.append('};')
    else:
        out.append('const blockfn blk_fn[1]={0};const u16 blk_pc[1]={0};')
    emit_interp(out)
    open(a.out, 'w').write('\n'.join(out) + '\n')

if __name__ == '__main__':
    main()
