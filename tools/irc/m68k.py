"""
m68k.py - tiny MC68000 instruction encoder (just the integer subset the code generator uses).

Operands (tuples):
  ('d', n) ('a', n)                    data / address register
  ('ind', n) ('post', n) ('pre', n)    (An) (An)+ -(An)
  ('dsp', n, disp)                     disp16(An)
  ('idx', n, disp8, 'd'|'a', xn, 'w'|'l')   disp8(An,Xn.size)
  ('abs', sym_or_None, value)          absolute long: symbol + addend (sym None -> plain number)
  ('imm', v)                           immediate; v is int or ('sym', name, add)

An encoded instruction is a list of items:
  int            one 16-bit word
  ('l', sym, add)   32-bit value (symbol address + add, or plain number when sym is None)
  ('rel', label)    16-bit PC-relative displacement to a label (relative to this word's own address)
"""

SZ = {'b': 0, 'w': 1, 'l': 2}
MOVE_SZ = {'b': 1, 'w': 3, 'l': 2}

CC = {'t': 0, 'f': 1, 'hi': 2, 'ls': 3, 'cc': 4, 'cs': 5, 'ne': 6, 'eq': 7, 'vc': 8, 'vs': 9,
      'pl': 10, 'mi': 11, 'ge': 12, 'lt': 13, 'gt': 14, 'le': 15}
CC_INV = {'t': 'f', 'f': 't', 'hi': 'ls', 'ls': 'hi', 'cc': 'cs', 'cs': 'cc', 'ne': 'eq', 'eq': 'ne',
          'vc': 'vs', 'vs': 'vc', 'pl': 'mi', 'mi': 'pl', 'ge': 'lt', 'lt': 'ge', 'gt': 'le', 'le': 'gt'}
# predicate when the two compare operands are swapped
CC_SWAP = {'eq': 'eq', 'ne': 'ne', 'hi': 'cs', 'cs': 'hi', 'ls': 'cc', 'cc': 'ls',
           'gt': 'lt', 'lt': 'gt', 'ge': 'le', 'le': 'ge'}


class AsmError(Exception):
    pass


def imm_words(v, size):
    if isinstance(v, tuple):
        if size != 'l':
            raise AsmError("symbolic immediate must be long")
        return [('l', v[1], v[2])]
    if size == 'b':
        return [v & 0xFF]
    if size == 'w':
        return [v & 0xFFFF]
    return [('l', None, v & 0xFFFFFFFF)]


def ea(op, size='l'):
    """-> (6-bit mode/reg field, [extension items])"""
    k = op[0]
    if k == 'd':
        return op[1], []
    if k == 'a':
        return 8 | op[1], []
    if k == 'ind':
        return 16 | op[1], []
    if k == 'post':
        return 24 | op[1], []
    if k == 'pre':
        return 32 | op[1], []
    if k == 'dsp':
        d = op[2]
        if not -32768 <= d <= 32767:
            raise AsmError(f"displacement out of range: {d}")
        return 40 | op[1], [d & 0xFFFF]
    if k == 'idx':
        _, n, d, xt, xn, xs = op
        if not -128 <= d <= 127:
            raise AsmError(f"index displacement out of range: {d}")
        w = ((1 if xt == 'a' else 0) << 15) | (xn << 12) | ((1 if xs == 'l' else 0) << 11) | (d & 0xFF)
        return 48 | n, [w]
    if k == 'abs':
        return 0x39, [('l', op[1], op[2])]
    if k == 'imm':
        return 0x3C, imm_words(op[1], size)
    raise AsmError(f"bad operand {op}")


def _chk(cond, what):
    if not cond:
        raise AsmError("illegal 68000 encoding: " + what)


def is_dn(op):
    return op[0] == 'd'


def move(size, src, dst):
    """MOVE / MOVEA"""
    _chk(not (src[0] == 'a' and size == 'b'), "move.b An,<ea>")
    _chk(dst[0] != 'imm', "move to immediate")
    s, sx = ea(src, size)
    if dst[0] == 'a':
        if size == 'b':
            raise AsmError("movea.b")
        d, dx = 8 | dst[1], []
    else:
        d, dx = ea(dst, size)
    # destination field: register in bits 11-9, mode in bits 8-6
    dmode, dreg = d >> 3, d & 7
    w = (MOVE_SZ[size] << 12) | (dreg << 9) | (dmode << 6) | s
    return [w] + sx + dx


def moveq(v, dn):
    if not -128 <= v <= 127:
        raise AsmError("moveq range")
    return [0x7000 | (dn << 9) | (v & 0xFF)]


def lea(src, an):
    s, sx = ea(src)
    return [0x41C0 | (an << 9) | s] + sx


def pea(src):
    s, sx = ea(src)
    return [0x4840 | s] + sx


# ---- arithmetic: <op> <ea>,Dn  and  <op> Dn,<ea>
_BASE = {'add': 0xD000, 'sub': 0x9000, 'and': 0xC000, 'or': 0x8000, 'cmp': 0xB000}
_IMM = {'add': 0x0600, 'sub': 0x0400, 'cmp': 0x0C00, 'and': 0x0200, 'or': 0x0000, 'eor': 0x0A00}


def alu_to_dn(op, size, src, dn):
    _chk(not (src[0] == 'a' and size == 'b'), f"{op}.b An,Dn")
    s, sx = ea(src, size)
    return [_BASE[op] | (dn << 9) | (SZ[size] << 6) | s] + sx


def alu_from_dn(op, size, dn, dst):
    """add/sub/and/or Dn,<ea> ; eor Dn,<ea>"""
    _chk(dst[0] not in ('a', 'imm'), f"{op} Dn,{dst[0]}")
    d, dx = ea(dst, size)
    if op == 'eor':
        return [0xB100 | (dn << 9) | (SZ[size] << 6) | d] + dx
    return [_BASE[op] | (dn << 9) | ((4 + SZ[size]) << 6) | d] + dx


def alu_imm(op, size, v, dst):
    _chk(dst[0] not in ('a', 'imm'), f"{op}i to {dst[0]}")
    d, dx = ea(dst, size)
    return [_IMM[op] | (SZ[size] << 6) | d] + imm_words(v, size) + dx


def adda(op, src, an):
    """adda.l / suba.l / cmpa.l"""
    s, sx = ea(src, 'l')
    base = {'add': 0xD1C0, 'sub': 0x91C0, 'cmp': 0xB1C0}[op]
    return [base | (an << 9) | s] + sx


def addq(op, size, v, dst):
    if not 1 <= v <= 8:
        raise AsmError("addq range")
    _chk(not (dst[0] == 'a' and size == 'b'), "addq.b An")
    _chk(dst[0] != 'imm', "addq to imm")
    d, dx = ea(dst, size)
    base = 0x5000 if op == 'add' else 0x5100
    return [base | ((v & 7) << 9) | (SZ[size] << 6) | d] + dx


def unary(op, size, dst):
    base = {'neg': 0x4400, 'not': 0x4600, 'clr': 0x4200, 'tst': 0x4A00}[op]
    _chk(dst[0] not in ('a', 'imm'), f"{op} on {dst[0]} (tst An is 68020+)")
    d, dx = ea(dst, size)
    return [base | (SZ[size] << 6) | d] + dx


def ext(size, dn):
    """size 'w': byte->word ; 'l': word->long"""
    return [(0x4880 if size == 'w' else 0x48C0) | dn]


def swap(dn):
    return [0x4840 | dn]


def shift(kind, size, count, dn):
    """kind: lsl lsr asl asr ; count: ('imm', 1..8) or ('d', n)"""
    typ = 0 if kind[:2] == 'as' else 1
    dr = 1 if kind.endswith('l') else 0
    if count[0] == 'imm':
        c = count[1]
        if not 1 <= c <= 8:
            raise AsmError("shift count")
        return [0xE000 | ((c & 7) << 9) | (dr << 8) | (SZ[size] << 6) | (typ << 3) | dn]
    return [0xE000 | (count[1] << 9) | (dr << 8) | (SZ[size] << 6) | 0x20 | (typ << 3) | dn]


def muldiv(kind, src, dn):
    _chk(src[0] != 'a', "mul/div by An")
    base = {'mulu': 0xC0C0, 'muls': 0xC1C0, 'divu': 0x80C0, 'divs': 0x81C0}[kind]
    s, sx = ea(src, 'w')
    return [base | (dn << 9) | s] + sx


def scc(cc, dst):
    _chk(dst[0] not in ('a', 'imm'), "scc")
    d, dx = ea(dst, 'b')
    return [0x50C0 | (CC[cc] << 8) | d] + dx


def bcc(cc, label):
    """16-bit displacement branch; cc 'ra' = BRA, 'sr' = BSR"""
    c = {'ra': 0, 'sr': 1}.get(cc)
    if c is None:
        c = CC[cc]
    return [0x6000 | (c << 8), ('rel', label)]


def jsr(dst):
    d, dx = ea(dst)
    return [0x4E80 | d] + dx


def jmp(dst):
    d, dx = ea(dst)
    return [0x4EC0 | d] + dx


def rts():
    return [0x4E75]


def link(an, disp):
    return [0x4E50 | an, disp & 0xFFFF]


def unlk(an):
    return [0x4E58 | an]


def movem_to_pre(regs):
    """movem.l regs,-(sp); regs = list of ('d'|'a', n)"""
    m = 0
    for k, n in regs:
        bit = n if k == 'a' else 8 + n     # predecrement: bit0 = A7 ... bit15 = D0 -> reversed order
        m |= 1 << (15 - (8 + n if k == 'a' else n))
    return [0x48E7, m]


def movem_from_post(regs):
    """movem.l (sp)+,regs"""
    m = 0
    for k, n in regs:
        m |= 1 << ((8 + n) if k == 'a' else n)
    return [0x4CDF, m]
