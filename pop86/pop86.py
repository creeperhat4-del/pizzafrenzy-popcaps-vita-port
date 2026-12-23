#!/usr/bin/env python3
"""pop86: translates a 32-bit Windows program (no relocations needed) to C for any little-endian machine.

    pop86.py <program.exe> <out dir> [--files N]

Guest memory is one block: host address = G + guest address. Each x86 function becomes `void F_<address>(cpu_t *c)`; the guest's registers are
locals inside it and are written back to *c at calls and returns. The guest stack is used exactly as on the PC (arguments, return addresses).
Flags are computed at each instruction into locals; the C compiler drops the ones nobody reads. x87 values are doubles (what the MSVC runtime's
53-bit setting gives). Output: pop_NN.c, pop_funcs.h, pop_table.c (address -> function), image.bin (the loaded program), imports.txt.
"""
import argparse, collections, os, re, struct, sys
import capstone
from capstone import x86 as X

ap = argparse.ArgumentParser(); ap.add_argument('exe'); ap.add_argument('out'); ap.add_argument('--files', type=int, default=16)
A = ap.parse_args(); os.makedirs(A.out, exist_ok=True)

# ---- the program file
B = open(A.exe, 'rb').read(); o = struct.unpack_from('<I', B, 60)[0]
nsec = struct.unpack_from('<H', B, o + 6)[0]; so = struct.unpack_from('<H', B, o + 20)[0]
ENTRY, BASE, SIZE = (struct.unpack_from('<I', B, o + 24 + k)[0] for k in (16, 28, 56)); ENTRY += BASE
IMG = bytearray(SIZE); IMG[:0x400] = B[:0x400]; SEC = {}
for i in range(nsec):
    s = o + 24 + so + 40 * i; vs, va, rs, ro = struct.unpack_from('<4I', B, s + 8); n = min(rs, vs if vs else rs)
    IMG[va:va + n] = B[ro:ro + n]; SEC[B[s:s + 8].rstrip(b'\0').decode()] = (BASE + va, BASE + va + max(vs, 1))
T0, T1 = SEC['.text']
def u32(a): return struct.unpack_from('<I', IMG, a - BASE)[0]
IMP = {}; i = struct.unpack_from('<I', B, o + 24 + 104)[0]; names = []
while struct.unpack_from('<I', IMG, i + 12)[0]:
    L = struct.unpack_from('<5I', IMG, i); dll = bytes(IMG[L[3]:L[3] + 64]).split(b'\0')[0].decode().split('.')[0].upper(); k = L[0] or L[4]; t = L[4]
    while (v := struct.unpack_from('<I', IMG, k)[0]):
        nm = f'{dll}_ord{v & 0xffff}' if v >> 31 else bytes(IMG[v + 2:v + 80]).split(b'\0')[0].decode()
        IMP[BASE + t] = nm; struct.pack_into('<I', IMG, t, 0xF0000000 + len(names) * 4); names.append(nm); k += 4; t += 4
    i += 20

# ---- finding the functions
MD = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); MD.detail = True; CACHE = {}
def dis(a):
    if a not in CACHE:
        CACHE[a] = next(MD.disasm(bytes(IMG[a - BASE:a - BASE + 16]), a, 1), None) if T0 <= a < T1 else None
    return CACHE[a]
def intext(v): return T0 <= v < T1
def table(a):  # a switch's jump table. memcpy's tables begin with an entry that is never used, or are read backwards from their end
    r = []; a0 = a
    if not (intext(u32(a)) and dis(u32(a))): a += 4
    while a + 4 <= T1 and intext(v := u32(a)) and dis(v) and len(r) < 1024 and (not r or a not in LABELS) and a not in r: r.append(v); a += 4  # (a table ends where its own code begins)
    a = a0 - 4
    for _ in range(8):
        if a in LABELS or not (intext(v := u32(a)) and dis(v)) or (r and abs(v - r[0]) > 0x1000): break  # (entries lie near each other)
        r.append(v); a -= 4
    return r
LABELS = set(); FUNCS = {}; CALLED = {ENTRY}; todo = [ENTRY]; weak = set(); BAD = collections.Counter()
NORET = set()
STRONG = {ENTRY}  # called directly: only these end another function (an address in data may be no function at all)
def walk(f):
    """the instructions reached from f by jumps; new functions go to todo"""
    ins = {}; st = [f]; jt = {}
    while st:
        a = st.pop()
        while a not in ins:
            if a != f and a in STRONG: ins[a] = None; break  # runs into another function: a tail call
            d = dis(a)
            if d is None:
                if os.environ.get('POP86_WHY') and int(os.environ['POP86_WHY'], 16) == f: print(f'{f:x}: no instruction at {a:x}', file=sys.stderr)
                return None
            ins[a] = d; g = d.group; m = d.mnemonic
            if m in ('repz ret', 'rep ret', 'bnd ret'): m = 'ret'  # (the 2-byte return AMD advised)
            for op in d.operands:
                if op.type == X.X86_OP_IMM and m not in ('call',) and not m.startswith('j') and intext(v := op.imm & 0xffffffff): cand(v)
            if m in ('ljmp', 'lcall', 'in', 'out', 'insb', 'insd', 'outsb', 'outsd', 'iretd', 'cli', 'sti', 'arpl', 'bound', 'into', 'retf', 'les', 'lds', 'salc', 'aam', 'aad', 'aaa', 'aas', 'daa', 'das', 'enter') or (
                    m in ('call', 'jmp') and d.operands[0].size == 6):
                if os.environ.get('POP86_WHY') and int(os.environ['POP86_WHY'], 16) == f: print(f'{f:x}: {m} at {a:x}', file=sys.stderr)
                return None  # no compiler writes that: not code
            if m == 'call':
                if d.operands[0].type == X.X86_OP_IMM:
                    v = d.operands[0].imm & 0xffffffff
                    if not intext(v): return None
                    STRONG.add(v)
                    if v not in CALLED: CALLED.add(v); todo.append(v)
            elif m == 'jmp':
                p = d.operands[0]
                if p.type == X.X86_OP_IMM: st.append(p.imm & 0xffffffff)
                elif p.type == X.X86_OP_MEM and p.mem.index and p.mem.scale == 4 and intext(p.mem.disp & 0xffffffff):
                    jt[a] = table(p.mem.disp & 0xffffffff); st += jt[a]
                    if os.environ.get('POP86_WHY') and int(os.environ['POP86_WHY'], 16) == f: print(f'{f:x}: table at {p.mem.disp & 0xffffffff:x} from {a:x}: ' + ' '.join(f'{x:x}' for x in jt[a]), file=sys.stderr)
                break
            elif m.startswith('j') or m.startswith('loop'):
                v = d.operands[0].imm & 0xffffffff; LABELS.add(v); st.append(v)
            elif m.startswith('ret') or m in ('int3', 'hlt', 'ud2'): break
            a += d.size
    return ins, jt
def cand(v):
    if v not in CALLED and v not in weak: weak.add(v)
def drain():
    while todo:
        f = todo.pop()
        if f in FUNCS: continue
        r = walk(f)
        if r: FUNCS[f] = r
        else: BAD[f] += 1
drain()
for name, (a, e) in SEC.items():
    if name in ('.rdata', '.data'):
        for p in range(a, e - 3, 4):
            if intext(v := u32(p)): cand(v)
inside = lambda: {x for r in FUNCS.values() for x in r[0]}
while weak:  # addresses used as data: handlers, tables of functions, callbacks
    w = sorted(weak); weak.clear(); ins = inside(); SEEN = globals().setdefault('SEEN', set())
    for v in w:
        if v in SEEN or v in CALLED: continue
        SEEN.add(v); d = dis(v)
        if d is None or d.mnemonic in ('int3',) or (d.mnemonic == 'add' and d.bytes[:2] == b'\0\0'): continue
        CALLED.add(v); todo.append(v); drain()
        if v in BAD: CALLED.discard(v)
# functions found late cut the earlier ones: walk all again with the full list
CALLED &= set(FUNCS) | {ENTRY}; STRONG &= CALLED
for f in list(FUNCS): FUNCS[f] = walk(f) or FUNCS[f]
drain()

# ---- C
R32 = ['eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi']
R16 = {'ax': 'eax', 'cx': 'ecx', 'dx': 'edx', 'bx': 'ebx', 'sp': 'esp', 'bp': 'ebp', 'si': 'esi', 'di': 'edi'}
R8 = {'al': ('eax', 0), 'ah': ('eax', 8), 'cl': ('ecx', 0), 'ch': ('ecx', 8), 'dl': ('edx', 0), 'dh': ('edx', 8), 'bl': ('ebx', 0), 'bh': ('ebx', 8)}
CC = {'o': 'of', 'no': '!of', 'b': 'cf', 'ae': '!cf', 'e': 'zf', 'ne': '!zf', 'be': '(cf|zf)', 'a': '!(cf|zf)', 's': 'sf', 'ns': '!sf', 'p': 'pf', 'np': '!pf',
      'l': '(sf!=of)', 'ge': '(sf==of)', 'le': '(zf|(sf!=of))', 'g': '(!zf&&sf==of)'}
UNSUP = collections.Counter()
HK = {}; HF = {}; hf = f'{os.path.dirname(os.path.abspath(__file__))}/hooks/{os.path.basename(A.out.rstrip("/")).replace("out_", "")}.txt'  # parts replaced by native functions
if os.path.exists(hf):
    for l in open(hf):
        if l.strip() and l[0] != '#': x, y, nm = l.split()[:3]; (HF.__setitem__(int(x, 16), nm) if y == 'func' else HK.__setitem__(int(x, 16), (int(y, 16), nm)))
def ea(d, op):
    m = op.mem; p = []
    if 0x67 in d.prefix: raise KeyError('16-bit address')  # (only in bytes that are not code)
    if m.base: p.append(d.reg_name(m.base) if d.reg_name(m.base) in R32 else f'(u16){R16[d.reg_name(m.base)]}')
    if m.index: p.append(f'{d.reg_name(m.index)}*{m.scale}' if m.scale > 1 else d.reg_name(m.index))
    v = m.disp & 0xffffffff
    if v or not p: p.append(f'0x{v:x}u')
    s = '(u32)(' + '+'.join(p) + ')'
    if m.segment == X.X86_REG_FS: s = f'(c->fs+{s})'
    return s
def rd(d, op):
    if op.type == X.X86_OP_IMM: return f'0x{op.imm & ((1 << 8 * op.size) - 1):x}u'
    if op.type == X.X86_OP_MEM:
        if op.size not in (1, 2, 4): raise KeyError(op.size)
        return f'M{op.size * 8}({ea(d, op)})'
    r = d.reg_name(op.reg)
    if r in R32: return r
    if r in R16: return f'(u16){R16[r]}'
    if r in R8: return f'(u8)({R8[r][0]}>>{R8[r][1]})' if R8[r][1] else f'(u8){R8[r][0]}'
    raise KeyError(r)
def wr(d, op, v):
    if op.type == X.X86_OP_MEM: return f'M{op.size * 8}({ea(d, op)})=({v});'
    r = d.reg_name(op.reg)
    if r in R32: return f'{r}=({v});'
    if r in R16: return f'{R16[r]}=({R16[r]}&0xffff0000u)|(u16)({v});'
    if r in R8: q, s = R8[r]; return f'{q}=({q}&0x{0xffffffff ^ (0xff << s):x}u)|((u32)(u8)({v})<<{s});'
    raise KeyError(r)
def szp(n): return f'zf=(u{n})r==0;sf=(u{n})r>>{n - 1};pf=PAR(r);'
SAVE = ''.join(f'c->{r}={r};' for r in R32); LOAD = ''.join(f'{r}=c->{r};' for r in R32)
CUR = 0  # the function being emitted (PFS: profiling builds note it again after each call)
def call(t): return f'{SAVE}{t}{LOAD}PFS(0x{CUR:x}u);'
def x87(d):
    b = bytes(d.bytes); k = 0
    while k < len(b) and b[k] in (0x66, 0x64, 0xf2, 0xf3, 0x9b): k += 1
    if k >= len(b) or not 0xd8 <= b[k] <= 0xdf: return ''
    o, mr = b[k], b[k + 1]; g = mr >> 3 & 7; i = mr & 7
    ar = ['ST(0)=ST(0)+V;', 'ST(0)=ST(0)*V;', 'FCMP(ST(0),V);', 'FCMP(ST(0),V);FPOP;', 'ST(0)=ST(0)-V;', 'ST(0)=V-ST(0);', 'ST(0)=ST(0)/V;', 'ST(0)=V/ST(0);']
    if mr < 0xc0:
        e = ea(d, d.operands[0])
        if o in (0xd8, 0xdc, 0xda, 0xde):
            v = {0xd8: 'MF', 0xdc: 'MD', 0xda: '(double)(s32)M32', 0xde: '(double)(s16)M16'}[o] + f'({e})'
            return '{double V=' + v + ';' + ar[g] + '}'
        t = {(0xd9, 0): f'FPUSH(MF({e}));', (0xd9, 2): f'MF({e})=(float)ST(0);', (0xd9, 3): f'MF({e})=(float)ST(0);FPOP;', (0xd9, 5): f'c->fcw=M16({e});', (0xd9, 7): f'M16({e})=c->fcw|0x40;',
             (0xd9, 4): f'p_fldenv(c,{e});', (0xd9, 6): f'p_fnstenv(c,{e});',
             (0xdb, 0): f'FPUSH((double)(s32)M32({e}));', (0xdb, 2): f'M32({e})=(u32)p_rnd32(c,ST(0));', (0xdb, 3): f'M32({e})=(u32)p_rnd32(c,ST(0));FPOP;', (0xdb, 5): f'FPUSH(p_ld80({e}));', (0xdb, 7): f'p_st80({e},ST(0));FPOP;',
             (0xdd, 0): f'FPUSH(MD({e}));', (0xdd, 2): f'MD({e})=ST(0);', (0xdd, 3): f'MD({e})=ST(0);FPOP;', (0xdd, 7): f'M16({e})=FSW;', (0xdd, 4): f'p_frstor(c,{e});', (0xdd, 6): f'p_fnsave(c,{e});',
             (0xdf, 0): f'FPUSH((double)(s16)M16({e}));', (0xdf, 2): f'M16({e})=(u16)p_rnd32(c,ST(0));', (0xdf, 3): f'M16({e})=(u16)p_rnd32(c,ST(0));FPOP;', (0xdf, 5): f'p_fild64(c,{e});', (0xdf, 7): f'p_fistp64(c,{e});'}.get((o, g))
        return t
    if o == 0xd8: return f'{{double V=ST({i});{ar[g]}}}'
    if o in (0xdc, 0xde):
        if (o, mr) == (0xde, 0xd9): return 'FCMP(ST(0),ST(1));FPOP;FPOP;'
        e = {0: f'ST({i})+ST(0)', 1: f'ST({i})*ST(0)', 4: f'ST(0)-ST({i})', 5: f'ST({i})-ST(0)', 6: f'ST(0)/ST({i})', 7: f'ST({i})/ST(0)'}.get(g)
        return e and f'ST({i})={e};' + ('FPOP;' if o == 0xde else '')
    if o == 0xd9:
        if g == 0: return f'{{double V=ST({i});FPUSH(V);}}'
        if g == 1: return f'{{double V=ST({i});ST({i})=ST(0);ST(0)=V;}}'
        return {0xd0: ';', 0xe0: 'ST(0)=-ST(0);', 0xe1: 'ST(0)=fabs(ST(0));', 0xe4: 'FCMP(ST(0),0.0);', 0xe5: 'p_fxam(c);', 0xe8: 'FPUSH(1.0);', 0xe9: 'FPUSH(3.3219280948873623);', 0xea: 'FPUSH(1.4426950408889634);',
                0xeb: 'FPUSH(3.141592653589793);', 0xec: 'FPUSH(0.3010299956639812);', 0xed: 'FPUSH(0.6931471805599453);', 0xee: 'FPUSH(0.0);', 0xf0: 'ST(0)=exp2(ST(0))-1.0;',
                0xf1: '{double V=ST(1)*log2(ST(0));FPOP;ST(0)=V;}', 0xf2: 'ST(0)=tan(ST(0));FPUSH(1.0);c->fsw&=~0x400;', 0xf3: '{double V=atan2(ST(1),ST(0));FPOP;ST(0)=V;}', 0xf4: 'p_fxtract(c);', 0xf5: 'ST(0)=remainder(ST(0),ST(1));c->fsw&=~0x4700;',
                0xf6: 'c->top=(c->top-1)&7;', 0xf7: 'FPOP;', 0xf8: 'p_fprem(c);', 0xf9: '{double V=ST(1)*log2(ST(0)+1.0);FPOP;ST(0)=V;}', 0xfa: 'ST(0)=sqrt(ST(0));', 0xfb: '{double V=ST(0);ST(0)=sin(V);FPUSH(cos(V));c->fsw&=~0x400;}',
                0xfc: 'ST(0)=p_rnd(c,ST(0));', 0xfd: 'ST(0)=ldexp(ST(0),(int)ST(1));', 0xfe: 'ST(0)=sin(ST(0));c->fsw&=~0x400;', 0xff: 'ST(0)=cos(ST(0));c->fsw&=~0x400;'}.get(mr)
    if o == 0xda:
        if mr == 0xe9: return 'FCMP(ST(0),ST(1));FPOP;FPOP;'
        return g < 4 and f'if({["cf", "zf", "(cf|zf)", "pf"][g]})ST(0)=ST({i});' or None
    if o == 0xdb:
        if mr == 0xe2: return 'c->fsw&=0x7f00;'
        if mr == 0xe3: return 'c->fcw=0x37f;c->fsw=0;c->top=0;'
        if g in (5, 6): return f'FCMI(ST(0),ST({i}));'
        return g < 4 and f'if(!{["cf", "zf", "(cf|zf)", "pf"][g]})ST(0)=ST({i});' or None
    if o == 0xdd: return {0: ';', 2: f'ST({i})=ST(0);', 3: f'ST({i})=ST(0);FPOP;', 4: f'FCMP(ST(0),ST({i}));', 5: f'FCMP(ST(0),ST({i}));FPOP;'}.get(g)
    if mr == 0xe0: return 'eax=(eax&0xffff0000u)|FSW;'
    return g in (5, 6) and f'FCMI(ST(0),ST({i}));FPOP;' or None
def mmx(d):
    m = d.mnemonic; ops = d.operands
    def q(op):
        if op.type == X.X86_OP_MEM: return f'M{op.size * 8}({ea(d, op)})' if op.size in (4, 8) else None
        if op.type == X.X86_OP_IMM: return str(op.imm & 255)
        r = d.reg_name(op.reg); return f'c->mm[{r[2]}]' if re.fullmatch(r'mm\d', r) else r if r in R32 else None
    if m == 'emms': return ';'
    if not ops or not any(o.type == X.X86_OP_REG and re.fullmatch(r'mm\d', d.reg_name(o.reg)) for o in ops): return None
    v = [q(x) for x in ops]
    if None in v: return None
    if m == 'movd': return f'{v[0]}=(u32)({v[1]});' 
    if m == 'movq': return f'{v[0]}={v[1]};'
    if len(v) == 2: return f'{v[0]}=p_{m}({v[0]},{v[1]});' if re.fullmatch(r'(p(add|sub|mul|madd|and|or|xor|unpck|ack|s[rl][la]|cmp)\w*)', m) else None
def tr(d):
    m = d.mnemonic; p = d.operands; n = p[0].size * 8 if p else 32
    if m.startswith(('rep', 'lock')): m = m.split(' ', 1)[1] if ' ' in m else m
    rep = {0xf3: 'rep', 0xf2: 'repne'}.get(d.prefix[0], '')
    t = x87(d)
    if t: return t
    if t is None: return None
    if m in ('nop', 'wait', 'fwait', 'pause'): return ';'
    if m == 'mov': return wr(d, p[0], rd(d, p[1])) if p[1].type != X.X86_OP_REG or d.reg_name(p[1].reg) not in ('es', 'ds', 'cs', 'ss', 'fs', 'gs') else None
    if m == 'movzx': return wr(d, p[0], rd(d, p[1]))
    if m == 'movsx': return wr(d, p[0], f'(u{n})(s{n})(s{p[1].size * 8})({rd(d, p[1])})')
    if m == 'lea': return wr(d, p[0], ea(d, p[1]))
    if m == 'push': return f'{{u32 t={rd(d, p[0])};esp-=4;M32(esp)=t;}}' if p[0].type != X.X86_OP_IMM else f'esp-=4;M32(esp)=0x{p[0].imm & 0xffffffff:x}u;'
    if m == 'pop': return f'{{u32 t=M32(esp);esp+=4;{wr(d, p[0], "t")}}}'
    if m == 'leave': return 'esp=ebp;ebp=M32(esp);esp+=4;'
    if m in ('pushal', 'popal'): return f'p_{m}();'.upper()
    if m in ('pushfd', 'pushf'): return 'esp-=4;M32(esp)=cf|2|pf<<2|zf<<6|sf<<7|0x200|of<<11;'
    if m in ('popfd', 'popf'): return '{u32 t=M32(esp);esp+=4;cf=t&1;pf=t>>2&1;zf=t>>6&1;sf=t>>7&1;of=t>>11&1;}'
    if m == 'sahf': return '{u32 t=eax>>8;cf=t&1;pf=t>>2&1;zf=t>>6&1;sf=t>>7&1;}'
    if m == 'lahf': return 'eax=(eax&0xffff00ffu)|(cf|2|pf<<2|zf<<6|sf<<7)<<8;'
    if m == 'cld': return 'df=0;'
    if m == 'std': return 'df=1;'
    if m == 'clc': return 'cf=0;'
    if m == 'stc': return 'cf=1;'
    if m == 'cmc': return 'cf=!cf;'
    if m == 'cdq': return 'edx=(u32)((s32)eax>>31);'
    if m == 'cwde': return 'eax=(u32)(s32)(s16)eax;'
    if m in ('xlatb', 'xlat'): return 'eax=(eax&0xffffff00u)|M8(ebx+(eax&0xff));'
    if m == 'cbw': return 'eax=(eax&0xffff0000u)|(u16)(s16)(s8)eax;'
    if m == 'cwd': return 'edx=(edx&0xffff0000u)|(u16)((s16)eax>>15);'
    if m == 'cpuid': return 'eax=ebx=ecx=edx=0;'
    if m == 'rdtsc': return '{u64 t=p_tsc();eax=(u32)t;edx=(u32)(t>>32);}'
    if m == 'bswap': return wr(d, p[0], f'__builtin_bswap32({rd(d, p[0])})')
    U = f'u{n}'
    if m in ('add', 'adc', 'sub', 'sbb', 'cmp', 'and', 'or', 'xor', 'test'):
        h = f'{{{U} a={rd(d, p[0])},b={rd(d, p[1])},r;'
        if m == 'add': h += 'r=a+b;cf=r<a;' + f'of=({U})((a^r)&(b^r))>>{n - 1};'
        elif m == 'adc': h += f'u64 t=(u64)a+b+cf;r=({U})t;cf=t>>{n}&1;of=({U})((a^r)&(b^r))>>{n - 1};'
        elif m in ('sub', 'cmp'): h += f'r=a-b;cf=a<b;of=({U})((a^b)&(a^r))>>{n - 1};'
        elif m == 'sbb': h += f'u64 t=(u64)a-b-cf;r=({U})t;cf=t>>{n}&1;of=({U})((a^b)&(a^r))>>{n - 1};'
        else: h += f'r=a{ {"and": "&", "test": "&", "or": "|", "xor": "^"}[m]}b;cf=of=0;'
        return h + szp(n) + ('' if m in ('cmp', 'test') else wr(d, p[0], 'r')) + '}'
    if m in ('inc', 'dec'): return f'{{{U} r={rd(d, p[0])}{"+" if m == "inc" else "-"}1;of=r==({U})0x{(1 << n - 1) - (m == "dec"):x}u;{szp(n)}{wr(d, p[0], "r")}}}'
    if m == 'neg': return f'{{{U} a={rd(d, p[0])},r=0-a;cf=a!=0;of=a==({U})0x{1 << n - 1:x}u;{szp(n)}{wr(d, p[0], "r")}}}'
    if m == 'not': return wr(d, p[0], f'~({rd(d, p[0])})')
    if m in ('shl', 'shr', 'sar', 'sal', 'rol', 'ror', 'rcl', 'rcr'):
        k = rd(d, p[1]) if len(p) > 1 else '1'
        b = {'shl': f'r=({U})((u64)a<<k);cf=(u64)a>>({n}-k)&1;of=(r>>{n - 1})^cf;', 'shr': f'r=({U})((u64)a>>k);cf=(u64)a>>(k-1)&1;of=a>>{n - 1};', 'sar': f'r=({U})((s64)(s{n})a>>k);cf=(s64)(s{n})a>>(k-1)&1;of=0;'}
        b['sal'] = b['shl']
        if m in b: e = b[m] + szp(n)
        elif m == 'rol': e = f'k&={n - 1};r=k?({U})(a<<k|a>>({n}-k)):a;cf=r&1;of=(r>>{n - 1})^cf;'
        elif m == 'ror': e = f'k&={n - 1};r=k?({U})(a>>k|a<<({n}-k)):a;cf=r>>{n - 1}&1;of=(r>>{n - 1}^r>>{n - 2})&1;'
        elif m == 'rcl': e = f'r=a;while(k--){{u32 t=r>>{n - 1}&1;r=({U})(r<<1|cf);cf=t;}}of=(r>>{n - 1})^cf;'
        else: e = f'r=a;while(k--){{u32 t=r&1;r=({U})(r>>1|({U})cf<<{n - 1});cf=t;}}of=(r>>{n - 1}^r>>{n - 2})&1;'
        return f'{{u32 k=({k})&31;if(k){{{U} a={rd(d, p[0])},r;{e}{wr(d, p[0], "r")}}}}}'
    if m in ('shld', 'shrd'):
        e = f'r=({U})(a<<k|b>>({n}-k));cf=a>>({n}-k)&1;' if m == 'shld' else f'r=({U})(a>>k|b<<({n}-k));cf=a>>(k-1)&1;'
        return f'{{u32 k=({rd(d, p[2])})&31;if(k){{{U} a={rd(d, p[0])},b={rd(d, p[1])},r;{e}of=(a^r)>>{n - 1};{szp(n)}{wr(d, p[0], "r")}}}}}'
    if m in ('mul', 'imul') and len(p) == 1:
        s = 's' if m == 'imul' else 'u'; ov = f't!=(s64)(s{n})t' if s == 's' else f't>>{n}!=0'
        st = {32: 'eax=(u32)t;edx=(u32)((u64)t>>32);', 16: 'eax=(eax&0xffff0000u)|(u16)t;edx=(edx&0xffff0000u)|(u16)(t>>16);', 8: 'eax=(eax&0xffff0000u)|(u16)t;'}[n]
        return f'{{{s}64 t=({s}64)({s}{n})eax*({s}{n})({rd(d, p[0])});{st}cf=of={ov};}}'
    if m == 'imul': a, b = (p[0], p[1]) if len(p) == 2 else (p[1], p[2]); return f'{{s64 t=(s64)(s{n})({rd(d, a)})*(s{n})({rd(d, b)});cf=of=t!=(s64)(s{n})t;{wr(d, p[0], f"({U})t")}}}'
    if m in ('div', 'idiv'):
        s = 's' if m == 'idiv' else 'u'
        if n == 32: return f'{{{s}64 a=({s}64)((u64)edx<<32|eax);{s}32 b=({s}32)({rd(d, p[0])});eax=(u32)(a/b);edx=(u32)(a%b);}}'
        if n == 16: return f'{{{s}32 a=({s}32)((edx<<16)|(u16)eax);{s}16 b=({s}16)({rd(d, p[0])});u16 q=(u16)(a/b),r=(u16)(a%b);eax=(eax&0xffff0000u)|q;edx=(edx&0xffff0000u)|r;}}'
        return f'{{{s}16 a=({s}16)eax;{s}8 b=({s}8)({rd(d, p[0])});u8 q=(u8)(a/b),r=(u8)(a%b);eax=(eax&0xffff0000u)|q|(u32)r<<8;}}'
    if m in ('bt', 'bts', 'btr', 'btc') and (p[0].type == X.X86_OP_REG or p[1].type == X.X86_OP_IMM):
        w = {'bt': '', 'bts': wr(d, p[0], f'a|({U})1<<k'), 'btr': wr(d, p[0], f'a&~(({U})1<<k)'), 'btc': wr(d, p[0], f'a^({U})1<<k')}[m]
        return f'{{{U} a={rd(d, p[0])};u32 k=({rd(d, p[1])})&{n - 1};cf=a>>k&1;{w}}}'
    if m in ('bt', 'bts', 'btr', 'btc') and p[0].type == X.X86_OP_MEM and p[0].size == 4:  # bit string in memory: the offset may pass the dword
        op = {'bt': '', 'bts': 'M32(q)=a|1u<<k;', 'btr': 'M32(q)=a&~(1u<<k);', 'btc': 'M32(q)=a^1u<<k;'}[m]
        return f'{{s32 o=(s32)({rd(d, p[1])});u32 q={ea(d, p[0])}+(u32)((o>>5)*4),k=(u32)o&31,a=M32(q);cf=a>>k&1;{op}}}'
    if m in ('bsf', 'bsr'): return f'{{u32 a={rd(d, p[1])};zf=a==0;if(a){{{wr(d, p[0], "__builtin_ctz(a)" if m == "bsf" else "31-__builtin_clz(a)")}}}}}'
    if m == 'xchg': return f'{{{U} a={rd(d, p[0])},b={rd(d, p[1])};{wr(d, p[0], "b")}{wr(d, p[1], "a")}}}'
    if m == 'xadd': return f'{{{U} a={rd(d, p[0])},b={rd(d, p[1])},r=a+b;cf=r<a;of=({U})((a^r)&(b^r))>>{n - 1};{szp(n)}{wr(d, p[1], "a")}{wr(d, p[0], "r")}}}'
    if m == 'cmpxchg':
        ac = {8: '(u8)eax', 16: '(u16)eax', 32: 'eax'}[n]; st = {8: 'eax=(eax&0xffffff00u)|a;', 16: 'eax=(eax&0xffff0000u)|a;', 32: 'eax=a;'}[n]
        return f'{{{U} a={rd(d, p[0])};zf=a=={ac};if(zf){{{wr(d, p[0], rd(d, p[1]))}}}else{{{st}}}}}'
    if m.startswith('set') and m[3:] in CC: return wr(d, p[0], CC[m[3:]])
    if m.startswith('cmov') and m[4:] in CC: return f'if({CC[m[4:]]}){{{wr(d, p[0], rd(d, p[1]))}}}'
    s = re.fullmatch(r'(movs|stos|lods|cmps|scas)([bwd])', m)
    if s:
        z = {'b': 1, 'w': 2, 'd': 4}[s[2]]; n = z * 8; D = f'(df?-{z}u:{z}u)'; k = s[1]; acc = {1: '(u8)eax', 2: '(u16)eax', 4: 'eax'}[z]
        if k == 'movs': e = f'M{n}(edi)=M{n}(esi);esi+={D};edi+={D};'
        elif k == 'stos': e = f'M{n}(edi)={acc};edi+={D};'
        elif k == 'lods': e = {1: 'eax=(eax&0xffffff00u)|M8(esi);', 2: 'eax=(eax&0xffff0000u)|M16(esi);', 4: 'eax=M32(esi);'}[z] + f'esi+={D};'
        else:
            l = f'u{n} a={"M%d(esi)" % n if k == "cmps" else acc},b=M{n}(edi),r=a-b;cf=a<b;of=(u{n})((a^b)&(a^r))>>{n - 1};' + szp(n) + (f'esi+={D};' if k == 'cmps' else '') + f'edi+={D};'
            return f'{{{l}}}' if not rep else f'while(ecx){{ecx--;{l}if({"!zf" if rep == "rep" else "zf"})break;}}'
        if not rep: return e
        fast = {'movs': f'if(!df){{p_movs(edi,esi,ecx*{z},{z});esi+=ecx*{z};edi+=ecx*{z};ecx=0;}}else ', 'stos': f'if(!df){{p_stos{n}(edi,eax,ecx);edi+=ecx*{z};ecx=0;}}else ', 'lods': ''}[k]
        return f'{fast}while(ecx){{ecx--;{e}}}'
    return mmx(d)
def has_try(f):  # it registers a C++ handler whose table has try blocks: an exception can continue in it
    for a, d in FUNCS[f][0].items():
        if d and d.mnemonic == 'push' and d.operands[0].type == X.X86_OP_IMM and intext(v := d.operands[0].imm & 0xffffffff):
            b = IMG[v - BASE:v - BASE + 6]
            if b[0] == 0xb8 and b[5] == 0xe9 and BASE <= (t := u32(v + 1)) < BASE + SIZE - 32 and u32(t) in (0x19930520, 0x19930521, 0x19930522) and u32(t + 12): return True
def emit(f):
    global CUR; CUR = f
    if f in HF and HF[f] == 'H_ftol2': return f'void F_{f:08x}(cpu_t*c){{{HF[f]}(c);}}'
    ins, jt = FUNCS[f]; order = sorted(ins); tgt = set()
    for a, d in ins.items():
        if d and (d.mnemonic[0] == 'j' or d.mnemonic.startswith('loop')) and d.operands[0].type == X.X86_OP_IMM: tgt.add(d.operands[0].imm & 0xffffffff)
        if a in jt: tgt |= set(jt[a])
    for k, a in enumerate(order):  # code that overlaps or runs on elsewhere needs a label there
        d = ins[a]
        if d and (k + 1 == len(order) or order[k + 1] != a + d.size): tgt.add(a + d.size)
    hk = [a for a in ins if a in HK and HK[a][0] in ins]; tgt |= {HK[a][0] for a in hk} | set(hk)
    tr_ = has_try(f); out = [(f'static void B_{f:08x}(cpu_t*c);void F_{f:08x}(cpu_t*c){{p_try(c,B_{f:08x});}}\nstatic ' if tr_ else '') + f'void {"B" if tr_ else "F"}_{f:08x}(cpu_t*c){{' + ('int hk=0;' if hk else '') + f'u8*const G_=pop_g();PFE(0x{f:x}u);', 'u32 ' + ','.join(f'{r}=c->{r}' for r in R32) + ',cf=0,zf=0,sf=0,of=0,pf=0,df=0;(void)(cf+zf+sf+of+pf+df);']
    if order[0] != f: out.append(f'goto L{f:08x};'); tgt.add(f)
    def go(v): return f'goto L{v:08x};' if v in ins and (ins[v] is not None) else f'{SAVE}F_{v:08x}(c);return;' if v in FUNCS else f'{SAVE}p_dyn(c,0x{v:x}u);return;'
    nx = None
    for a in order:
        d = ins[a]
        prev = nx
        if nx is not None and nx != a: out.append(go(nx))  # (code that runs on to another place)
        nx = None
        if d is None:
            if prev == a: out.append(go(a))  # runs into the next function
            continue
        lab = f'L{a:08x}:;' if a in tgt else ''
        if a in hk: lab += f'if(pop_native==1){{{SAVE}{HK[a][1]}(c);{LOAD}goto L{HK[a][0]:08x};}}if(pop_native==2&&!hk){{hk=1;{SAVE}hook_begin(c,{HK[a][1]},"{HK[a][1]}");{LOAD}}}'
        if a in {HK[x][0] for x in hk}: lab += f'if(hk){{hk=0;{SAVE}hook_end(c);}}'
        m = d.mnemonic; e = a + d.size; nx = e
        if m in ('repz ret', 'rep ret', 'bnd ret'): m = 'ret'
        if m == 'call':
            q = d.operands[0]
            if q.type == X.X86_OP_IMM: v = q.imm & 0xffffffff; t = f'esp-=4;M32(esp)=0x{e:x}u;' + call(f'F_{v:08x}(c);' if v in FUNCS else f'p_dyn(c,0x{v:x}u);')
            elif q.type == X.X86_OP_MEM and not q.mem.base and not q.mem.index and (q.mem.disp & 0xffffffff) in IMP: t = f'esp-=4;M32(esp)=0x{e:x}u;' + call(f'I_{IMP[q.mem.disp & 0xffffffff]}(c);')
            else: t = f'{{u32 t={rd(d, q)};esp-=4;M32(esp)=0x{e:x}u;{call("p_dyn(c,t);")}}}'
        elif m == 'jmp':
            q = d.operands[0]; nx = None
            if q.type == X.X86_OP_IMM: t = go(q.imm & 0xffffffff)
            elif a in jt: t = f'switch(M32({ea(d, q)})){{' + ''.join(f'case 0x{v:x}u:{go(v)}' for v in dict.fromkeys(jt[a])) + f'default:p_bad(c,0x{a:x}u);return;}}'
            elif q.type == X.X86_OP_MEM and not q.mem.base and not q.mem.index and (q.mem.disp & 0xffffffff) in IMP: t = f'{SAVE}I_{IMP[q.mem.disp & 0xffffffff]}(c);return;'
            elif bytes(IMG[a - BASE - 6:a - BASE + 2]) in (b'\x8b\x63\xfc\x8b\x6d\xfc\xff\xe0',) or bytes(IMG[a - BASE - 3:a - BASE + 2]) == b'\x8b\x63\xfc\xff\xe0': t = f'{SAVE}p_continue(c,eax);return;'
            else: t = f'{{u32 t={rd(d, q)};{SAVE}p_dyn(c,t);return;}}'
        elif m in ('jecxz', 'jcxz'): t = f'if(!ecx){go(d.operands[0].imm & 0xffffffff)}'
        elif m.startswith('loop'): t = f'if(--ecx{ {"loop": "", "loope": "&&zf", "loopne": "&&!zf"}[m]}){{{go(d.operands[0].imm & 0xffffffff)}}}'
        elif m[0] == 'j': t = f'if({CC[m[1:]]}){{{go(d.operands[0].imm & 0xffffffff)}}}'
        elif m.startswith('ret'): nx = None; t = f'esp+=0x{4 + (d.operands[0].imm if d.operands else 0):x};{SAVE}return;'
        elif m in ('int3', 'hlt', 'ud2'): nx = None; t = f'{SAVE}p_bad(c,0x{a:x}u);return;'
        else:
            try: t = tr(d)
            except KeyError: t = None
            if not t: UNSUP[m + ' ' + re.sub(r'0x[0-9a-f]+', 'N', d.op_str)] += 1; t = f'{SAVE}p_bad(c,0x{a:x}u);'
        out.append(lab + t)
    if nx is not None: out.append(go(nx))
    out.append('}'); s = '\n'.join(out)
    if f in HF:  # a native replacement: the translated body stays as T_ (for POP_NATIVE=0 and the check), F_ chooses
        s = s.replace(f'void F_{f:08x}(cpu_t*c){{', f'void T_{f:08x}(cpu_t*c){{', 1)
        s = f'void T_{f:08x}(cpu_t*c);\nvoid F_{f:08x}(cpu_t*c){{PFE(0x{f:x}u);if(pop_native==1){{{HF[f]}(c);return;}}if(!pop_native){{T_{f:08x}(c);return;}}nc_check(c,{HF[f]},T_{f:08x},"{HF[f]}");}}\n' + s
    return s
fs = sorted(FUNCS); per = len(fs) // A.files + 1
for k in range(A.files):
    open(f'{A.out}/pop_{k:02d}.c', 'w').write('#include "pop.h"\n#include "pop_funcs.h"\n#ifndef POP_G0\n#define G G_ /* (each function keeps the guest memory base in a local: the global would be reloaded after every store) */\n#endif\n' + '\n'.join(emit(f) for f in fs[k * per:(k + 1) * per]) + '\n')
open(f'{A.out}/pop_funcs.h', 'w').write('\n'.join(f'void F_{f:08x}(cpu_t*);' for f in fs) + '\n' + '\n'.join(f'void I_{n}(cpu_t*);' for n in sorted(set(names))) + '\n' + ''.join(f'void {v[1]}(cpu_t*);\n' for v in HK.values()) + ''.join(f'void {v}(cpu_t*);\n' for v in HF.values()))
open(f'{A.out}/pop_table.c', 'w').write('#include "pop.h"\n#include "pop_funcs.h"\nconst u32 pop_base=0x%xu,pop_size=0x%xu,pop_entry=0x%xu,pop_nfuncs=%d,pop_stamp=0x%xu;\nconst pop_ent pop_tab[]={\n' % (BASE, SIZE, ENTRY, len(fs), struct.unpack_from('<I', B, o + 8)[0])
    + '\n'.join(f'{{0x{f:x}u,F_{f:08x}}},' for f in fs) + '};\nconst u32 pop_nimports=%d;\nconst pop_imp pop_imports[]={\n' % len(names) + '\n'.join(f'{{"{n}",I_{n}}},' for n in names) + '};\n')
open(f'{A.out}/image.bin', 'wb').write(IMG); open(f'{A.out}/imports.txt', 'w').write('\n'.join(names) + '\n')
cov = len({x for r in FUNCS.values() for x, d in r[0].items() if d}); size = sum(d.size for a, d in {x: d for r in FUNCS.values() for x, d in r[0].items() if d}.items())
print(f'{len(fs)} functions, {cov} instructions, {size} of {T1 - T0} bytes of .text ({100 * size / (T1 - T0):.1f} %); {len(BAD)} starts rejected; not translated: {sum(UNSUP.values())}')
for k, v in UNSUP.most_common(400): print('  ', v, k)
