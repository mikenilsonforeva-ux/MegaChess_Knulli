"""
codegen.py - LLVM IR -> MC68000 code generator.

Register conventions
  d0, d1, a0, a1   scratch (never hold values across IR instructions)
  d2-d7, a2-a5     allocatable, callee-saved (ptr-typed values prefer a-regs)
  a6 frame pointer (LINK/UNLK), a7 stack pointer
  cdecl: arguments pushed right to left as 32-bit longs, caller pops, result in d0
Value representation: every integer of width < 32 is kept zero-extended ("canonical") in a 32-bit
register / stack slot.
"""
import os
import re
from . import m68k as M
from .irparse import (Inst, sizeof, resolve, gep_walk, sext32, IRError, PTR)

PRED_CC = {'eq': 'eq', 'ne': 'ne', 'ugt': 'hi', 'uge': 'cc', 'ult': 'cs', 'ule': 'ls',
           'sgt': 'gt', 'sge': 'ge', 'slt': 'lt', 'sle': 'le'}
D_REGS = [2, 3, 4, 5, 6, 7]
A_REGS = [2, 3, 4, 5]


def width(ty):
    if ty[0] == 'i':
        if ty[1] > 32:
            raise IRError(f"unsupported integer width i{ty[1]}")
        return ty[1]
    if ty[0] == 'ptr':
        return 32
    raise IRError(f"width of {ty}")


def szl(ty):
    w = width(ty)
    return 'b' if w <= 8 else 'w' if w <= 16 else 'l'


def mask(w):
    return (1 << w) - 1 if w < 32 else 0xFFFFFFFF


class Interval:
    __slots__ = ('name', 'cls', 'start', 'end', 'loc', 'param')

    def __init__(self, name, cls):
        self.name = name
        self.cls = cls
        self.start = 1 << 30
        self.end = -1
        self.loc = None
        self.param = None

    def touch(self, p):
        if p < self.start:
            self.start = p
        if p > self.end:
            self.end = p


class FuncGen:
    def __init__(self, prog, mod, f):
        self.prog = prog
        self.mod = mod
        self.f = f
        self.code = []          # list of instruction item-lists and ('L', label) markers
        self.nlab = 0
        self.fname = prog.sym(mod, f.name, True)

    # ------------------------------------------------------------------ utilities
    def label(self, bname):
        return f"{self.fname}${bname}"

    def newlabel(self):
        self.nlab += 1
        return f"{self.fname}$.L{self.nlab}"

    def emit(self, items):
        self.code.append(items)

    def place(self, lab):
        self.code.append(('L', lab))

    def sym(self, name):
        return self.prog.sym(self.mod, name, False)

    # ------------------------------------------------------------------ analysis
    def analyse(self):
        f = self.f
        self.defs = {}
        self.types = {}
        self.params = {}
        for i, (n, t) in enumerate(f.params):
            self.defs[n] = ('param', i)
            self.types[n] = t
        self.blocks = {b.name: b for b in f.blocks}
        self.insts = []
        for b in f.blocks:
            for ins in b.insts:
                if ins.dst:
                    self.defs[ins.dst] = ins
                    self.types[ins.dst] = ins.ty
                self.insts.append((b, ins))
        # uses
        self.uses = {}
        for b in f.blocks:
            for k, ins in enumerate(b.insts):
                for oi, v in enumerate(ins.ops):
                    if v[0] == 'r':
                        self.uses.setdefault(v[1], []).append((ins, oi))
                if ins.op == 'phi':
                    for v, lab in ins.x['inc']:
                        if v[0] == 'r':
                            self.uses.setdefault(v[1], []).append((ins, -1))
        # dead pure instructions
        PURE = {'add', 'sub', 'mul', 'and', 'or', 'xor', 'shl', 'lshr', 'ashr', 'icmp', 'select', 'zext',
                'sext', 'trunc', 'ptrtoint', 'inttoptr', 'bitcast', 'gep', 'copy', 'phi', 'udiv', 'sdiv',
                'urem', 'srem'}
        changed = True
        self.dead = set()
        while changed:
            changed = False
            for b, ins in self.insts:
                if ins.dst and ins.op in PURE and id(ins) not in self.dead and not self.uses.get(ins.dst):
                    self.dead.add(id(ins))
                    changed = True
                    for v in ins.ops:
                        if v[0] == 'r' and v[1] in self.uses:
                            self.uses[v[1]] = [u for u in self.uses[v[1]] if u[0] is not ins]
                    if ins.op == 'phi':
                        for v, lab in ins.x['inc']:
                            if v[0] == 'r' and v[1] in self.uses:
                                self.uses[v[1]] = [u for u in self.uses[v[1]] if u[0] is not ins]
        # allocas -> frame
        self.alloca = {}
        self.frame_alloca = 0
        for b, ins in self.insts:
            if ins.op == 'alloca':
                sz = sizeof(self.mod, ins.x['aty']) * ins.x['n']
                sz = (sz + 1) & ~1
                self.frame_alloca += sz
                self.alloca[ins.dst] = -self.frame_alloca     # offset below a6 (spill slots go further down)
        # foldable geps
        self.folded = set()
        for b, ins in self.insts:
            if ins.op != 'gep' or id(ins) in self.dead:
                continue
            us = self.uses.get(ins.dst, [])
            if not us:
                continue
            ok = True
            for u, oi in us:
                if u.op == 'load' and oi == 0:
                    continue
                if u.op == 'store' and oi == 1:
                    continue
                if u.op == 'gep' and oi == 0:
                    continue
                ok = False
                break
            if not ok:
                continue
            const, var = gep_walk(self.mod, ins.x['basety'], ins.ops[1:])
            if var and len(us) > 1:
                continue
            if os.environ.get('IRC_NOFOLD'):
                continue
            self.folded.add(id(ins))
        # fused icmp
        self.fused = set()
        for b in f.blocks if False else self.f.blocks:
            for k, ins in enumerate(b.insts):
                if ins.op != 'icmp' or id(ins) in self.dead:
                    continue
                us = self.uses.get(ins.dst, [])
                if len(us) != 1 or k + 1 >= len(b.insts):
                    continue
                u, oi = us[0]
                if u is b.insts[k + 1] and oi == 0 and u.op in ('cbr', 'select') and not os.environ.get('IRC_NOFUSE'):
                    self.fused.add(id(ins))
        # canonical-mask elision: results consumed only by store / trunc / icmp
        self.nocanon = set()
        for b, ins in self.insts:
            if ins.dst and ins.op in ('add', 'sub', 'mul', 'shl') and ins.ty[0] == 'i' and ins.ty[1] < 32:
                us = self.uses.get(ins.dst, [])
                if us and not os.environ.get('IRC_NOCANON') and all((u.op == 'store' and oi == 0) or u.op == 'trunc' or (u.op == 'icmp')
                              for u, oi in us):
                    self.nocanon.add(id(ins))

    def is_virtual(self, ins):
        return id(ins) in self.folded or id(ins) in self.fused or ins.op == 'alloca' or id(ins) in self.dead

    def expand(self, v, acc):
        """collect register names read when value v is evaluated"""
        if v[0] != 'r':
            return
        d = self.defs.get(v[1])
        if isinstance(d, Inst) and (id(d) in self.folded or id(d) in self.fused):
            for o in d.ops:
                self.expand(o, acc)
        elif isinstance(d, Inst) and d.op == 'alloca':
            return
        else:
            acc.append(v[1])

    def op_names(self, ins):
        acc = []
        if ins.op == 'phi':
            return acc
        for v in ins.ops:
            self.expand(v, acc)
        return acc

    # ------------------------------------------------------------------ liveness + allocation
    def allocate(self):
        f = self.f
        # positions
        cnt = 0
        self.bpos = {}
        self.bend = {}
        self.pos = {}
        self.emit_list = {}      # block name -> list of instructions to emit
        for b in f.blocks:
            self.bpos[b.name] = cnt + 1
            cnt += 2
            lst = []
            for ins in b.insts:
                if self.is_virtual(ins) or (ins.op == 'call' and ins.ops[0][0] == 'g' and
                                            ins.ops[0][1].startswith('llvm.lifetime')):
                    continue
                self.pos[id(ins)] = cnt
                lst.append(ins)
                cnt += 2
            self.emit_list[b.name] = lst
            self.bend[b.name] = cnt - 1      # = last use pos + 1
        succs = {}
        for b in f.blocks:
            t = b.insts[-1]
            s = []
            if t.op == 'br':
                s = [t.x['t']]
            elif t.op == 'cbr':
                s = [t.x['t'], t.x['f']]
            elif t.op == 'switch':
                s = [t.x['dflt']] + [l for _, l in t.x['cases']]
            succs[b.name] = s
        self.succs = succs
        # liveness
        gen = {b.name: set() for b in f.blocks}
        kill = {b.name: set() for b in f.blocks}
        phiuse = {b.name: set() for b in f.blocks}
        for b in f.blocks:
            for ins in b.insts:
                if id(ins) in self.dead:
                    continue
                if ins.op == 'phi':
                    kill[b.name].add(ins.dst)
                    for v, lab in ins.x['inc']:
                        acc = []
                        self.expand(v, acc)
                        phiuse[lab].update(acc)
                    continue
                if self.is_virtual(ins) and id(ins) not in self.fused and id(ins) not in self.folded:
                    continue
                if id(ins) in self.folded or id(ins) in self.fused or ins.op == 'alloca':
                    continue
                for n in self.op_names(ins):
                    if n not in kill[b.name]:
                        gen[b.name].add(n)
                if ins.dst:
                    kill[b.name].add(ins.dst)
        live_in = {b.name: set(gen[b.name]) for b in f.blocks}
        live_out = {b.name: set() for b in f.blocks}
        changed = True
        while changed:
            changed = False
            for b in reversed(f.blocks):
                out = set(phiuse[b.name])
                for s in succs[b.name]:
                    out |= live_in[s]
                if out != live_out[b.name]:
                    live_out[b.name] = out
                    changed = True
                inn = gen[b.name] | (out - kill[b.name])
                if inn != live_in[b.name]:
                    live_in[b.name] = inn
                    changed = True
        # intervals
        iv = {}

        def get(n):
            if n not in iv:
                t = self.types[n]
                iv[n] = Interval(n, 'A' if t[0] == 'ptr' else 'D')
            return iv[n]

        for n, t in f.params:
            it = get(n)
            it.touch(-1)
        for b in f.blocks:
            for n in live_in[b.name]:
                get(n).touch(self.bpos[b.name])
            for n in live_out[b.name]:
                get(n).touch(self.bend[b.name])
            for ins in self.emit_list[b.name]:
                p = self.pos[id(ins)]
                if ins.op == 'phi':
                    it = get(ins.dst)
                    it.touch(self.bpos[b.name])
                    for v, lab in ins.x['inc']:
                        acc = []
                        self.expand(v, acc)
                        tp = self.pos[id(self.f_blocks_term(lab))] if False else None
                    continue
                for n in self.op_names(ins):
                    get(n).touch(p)
                if ins.dst:
                    get(ins.dst).touch(p + 1)
        # phi copies: sources used at pred terminator, destinations written there
        for b in f.blocks:
            for ins in b.insts:
                if ins.op != 'phi' or id(ins) in self.dead:
                    continue
                dst = get(ins.dst)
                dst.touch(self.bpos[b.name])
                for v, lab in ins.x['inc']:
                    tp = self.pos[id(self.blocks[lab].insts[-1])]
                    acc = []
                    self.expand(v, acc)
                    for n in acc:
                        get(n).touch(tp)
                    dst.touch(tp + 1)
        # hull must also cover pos of terminator uses of values used only there (already via op_names)
        # ---- linear scan
        ivs = sorted(iv.values(), key=lambda x: (x.start, x.end))
        free = {'D': list(D_REGS), 'A': list(A_REGS)}
        active = {'D': [], 'A': []}
        self.nslots = 0
        spilled = []
        for it in ivs:
            if it.end < 0:
                it.end = it.start
            for cls in ('D', 'A'):
                still = []
                for a in active[cls]:
                    if a.end < it.start:
                        free[cls].append(a.loc[1])
                    else:
                        still.append(a)
                active[cls] = still
            cls = it.cls
            if free[cls] and not os.environ.get('IRC_NOREG'):
                # prefer lowest register number for determinism
                free[cls].sort()
                r = free[cls].pop(0)
                it.loc = ('d' if cls == 'D' else 'a', r)
                active[cls].append(it)
            else:
                # spill the interval (current or active) that ends last
                cand = max(active[cls], key=lambda a: a.end) if active[cls] else None
                if cand is not None and cand.end > it.end:
                    it.loc = cand.loc
                    active[cls].remove(cand)
                    active[cls].append(it)
                    cand.loc = None
                    spilled.append(cand)
                else:
                    spilled.append(it)
        self.loc = {}
        nparam = {n: i for i, (n, t) in enumerate(f.params)}
        base_slot = self.frame_alloca
        for it in ivs:
            if it.loc is None:
                if it.name in nparam:
                    it.loc = ('s', 8 + 4 * nparam[it.name])
                else:
                    self.nslots += 1
                    it.loc = ('s', -(base_slot + 4 * self.nslots))
            self.loc[it.name] = it.loc
        self.frame = self.frame_alloca + 4 * self.nslots
        self.used_regs = sorted({it.loc for it in ivs if it.loc[0] != 's'})
        self.intervals = ivs

    # ------------------------------------------------------------------ operand helpers
    def ctype(self, v, ty):
        """constant canonicalised for type"""
        w = width(ty)
        return ('c', v[1] & mask(w))

    def ae_of(self, v):
        """address expression of pointer value: (base, const, terms)"""
        if v[0] == 'g':
            return (('g', self.sym(v[1])), v[2], [])
        if v[0] == 'c':
            return (None, v[1], [])
        d = self.defs.get(v[1])
        if isinstance(d, Inst) and d.op == 'alloca':
            return (('frame', self.alloca[v[1]]), 0, [])
        if isinstance(d, Inst) and id(d) in self.folded:
            b, c, t = self.ae_of(d.ops[0])
            c2, t2 = gep_walk(self.mod, d.x['basety'], d.ops[1:])
            return (b, c + c2, t + t2)
        return (('reg', v[1]), 0, [])

    def is_ae(self, v):
        if v[0] != 'r':
            return False
        d = self.defs.get(v[1])
        return isinstance(d, Inst) and (d.op == 'alloca' or id(d) in self.folded)

    def val(self, v, ty=None):
        if v[0] == 'c':
            return ('c', v[1] & mask(width(ty))) if ty is not None else v
        if v[0] == 'g':
            return v
        if self.is_ae(v):
            return ('ae', self.ae_of(v))
        return ('r', self.loc[v[1]])

    def loc_ea(self, loc, size='l'):
        if loc[0] == 'd':
            return ('d', loc[1])
        if loc[0] == 'a':
            return ('a', loc[1])
        off = loc[1]
        if size == 'b':
            off += 3
        elif size == 'w':
            off += 2
        return ('dsp', 6, off)

    def src_ea(self, x, size='l'):
        """operand descriptor -> EA usable as a source of an instruction of this size"""
        if x[0] == 'c':
            return ('imm', x[1])
        if x[0] == 'g':
            return ('imm', ('sym', self.sym(x[1]), x[2]))
        if x[0] == 'r':
            return self.loc_ea(x[1], size)
        raise IRError("src_ea of ae")

    # ---- moves
    def mov_loc_loc(self, dst, src):
        if dst == src:
            return
        if dst[0] == 'a':
            self.emit(M.move('l', self.loc_ea(src), ('a', dst[1])))
        elif dst[0] == 'd':
            self.emit(M.move('l', self.loc_ea(src), ('d', dst[1])))
        else:
            if src[0] == 's':
                self.emit(M.move('l', self.loc_ea(src), ('d', 0)))
                self.emit(M.move('l', ('d', 0), self.loc_ea(dst)))
            else:
                self.emit(M.move('l', self.loc_ea(src), self.loc_ea(dst)))

    def mov_imm(self, dst_ea, v):
        """move.l #v, dst_ea ; dst_ea in {D reg, A reg, memory}"""
        if isinstance(v, int):
            v &= 0xFFFFFFFF
            sv = sext32(v)
            if dst_ea[0] == 'd' and -128 <= sv <= 127:
                self.emit(M.moveq(sv, dst_ea[1]))
                return
        if dst_ea[0] == 'a':
            if isinstance(v, int) and v == 0:
                self.emit(M.alu_to_dn('cmp', 'l', ('a', 0), 0)) if False else None
            self.emit(M.move('l', ('imm', v), dst_ea))
        else:
            self.emit(M.move('l', ('imm', v), dst_ea))

    def mov_val(self, dst, v, ty):
        """evaluate value v (of type ty) into location dst"""
        x = self.val(v, ty)
        dea = self.loc_ea(dst)
        k = x[0]
        if k == 'c':
            self.mov_imm(dea, x[1])
        elif k == 'g':
            self.emit(M.move('l', ('imm', ('sym', self.sym(x[1]), x[2])), dea))
        elif k == 'r':
            self.mov_loc_loc(dst, x[1])
        elif k == 'ae':
            ea = self.emit_ea(x[1])
            if dst[0] == 'a':
                self.emit(M.lea(ea, dst[1]))
            else:
                self.emit(M.lea(ea, 0))
                self.emit(M.move('l', ('a', 0), dea))

    def into_dreg(self, v, ty, scratch=0):
        """return data register number holding value v (loading into scratch if necessary)"""
        x = self.val(v, ty)
        if x[0] == 'r' and x[1][0] == 'd':
            return x[1][1]
        self.mov_val(('d', scratch), v, ty)
        return scratch

    def into_areg(self, loc, scratch=0):
        if loc[0] == 'a':
            return loc[1]
        self.emit(M.move('l', self.loc_ea(loc), ('a', scratch)))
        return scratch

    # ---- effective addresses
    def scale_d1(self, scale):
        """multiply d1 by constant scale (d0 may be used as temporary)"""
        if scale == 1:
            return
        if scale & (scale - 1) == 0:
            k = scale.bit_length() - 1
            self.shift_const('lsl', 1, k)
            return
        bits = bin(scale)[2:]
        self.emit(M.move('l', ('d', 1), ('d', 0)))
        for b in bits[1:]:
            self.emit(M.alu_to_dn('add', 'l', ('d', 1), 1))
            if b == '1':
                self.emit(M.alu_to_dn('add', 'l', ('d', 0), 1))

    def shift_const(self, kind, dn, k, size='l'):
        """shift register dn by constant k (uses d0 as count register when k > 8 and dn != 0)"""
        if k == 0:
            return
        if k <= 8:
            self.emit(M.shift(kind, size, ('imm', k), dn))
            return
        if dn == 0:
            while k > 0:
                s = min(k, 8)
                self.emit(M.shift(kind, size, ('imm', s), dn))
                k -= s
            return
        self.emit(M.moveq(k, 0))
        self.emit(M.shift(kind, size, ('d', 0), dn))

    def emit_ea(self, ae):
        base, const, terms = ae
        if not terms:
            if base is None:
                return ('abs', None, const & 0xFFFFFFFF)
            if base[0] == 'g':
                return ('abs', base[1], const)
            if base[0] == 'frame':
                return ('dsp', 6, base[1] + const)
            loc = self.loc[base[1]]
            n = self.into_areg(loc, 0)
            if not -32768 <= const <= 32767:
                if n != 0:
                    self.emit(M.move('l', ('a', n), ('a', 0)))
                    n = 0
                self.emit(M.adda('add', ('imm', const & 0xFFFFFFFF), 0))
                return ('ind', 0)
            return ('dsp', n, const) if const else ('ind', n)
        # variable terms -> index in d1
        first = True
        for (v, sc) in terms:
            if first:
                self.mov_term(1, v)
                self.scale_d1(sc)
                first = False
            else:
                self.mov_term(0, v)
                if sc != 1:
                    # scale d0 by sc using d1 as nothing: do it with shifts / adds on d0 via a tmp approach
                    self.scale_d0(sc)
                self.emit(M.alu_to_dn('add', 'l', ('d', 0), 1))
        if base is None:
            self.emit(M.move('l', ('imm', const & 0xFFFFFFFF), ('a', 1)))
            return ('idx', 1, 0, 'd', 1, 'l')
        if base[0] == 'g':
            self.emit(M.lea(('abs', base[1], const), 1))
            return ('idx', 1, 0, 'd', 1, 'l')
        if base[0] == 'frame':
            off = base[1] + const
            if -128 <= off <= 127:
                return ('idx', 6, off, 'd', 1, 'l')
            self.emit(M.lea(('dsp', 6, off), 1))
            return ('idx', 1, 0, 'd', 1, 'l')
        loc = self.loc[base[1]]
        n = self.into_areg(loc, 0)
        if -128 <= const <= 127:
            return ('idx', n, const, 'd', 1, 'l')
        self.emit(M.lea(('dsp', n, const), 1))
        return ('idx', 1, 0, 'd', 1, 'l')

    def mov_term(self, dn, v):
        ty = self.types.get(v[1], ('i', 32)) if v[0] == 'r' else ('i', 32)
        x = self.val(v, ty)
        if x[0] == 'c':
            self.mov_imm(('d', dn), sext32(x[1]))
        elif x[0] == 'r':
            self.emit(M.move('l', self.loc_ea(x[1]), ('d', dn)))
        else:
            raise IRError("bad index term")

    def scale_d0(self, scale):
        # multiply d0 by constant using d0 only plus a stack temp (rare path)
        if scale & (scale - 1) == 0:
            self.shift_const('lsl', 0, scale.bit_length() - 1)
            return
        bits = bin(scale)[2:]
        self.emit(M.move('l', ('d', 0), ('pre', 7)))
        for b in bits[1:]:
            self.emit(M.alu_to_dn('add', 'l', ('d', 0), 0))
            if b == '1':
                self.emit(M.alu_to_dn('add', 'l', ('ind', 7), 0))
        self.emit(M.addq('add', 'l', 4, ('a', 7)))

    def ea_regs(self, ea):
        s = set()
        if ea[0] in ('d', 'a', 'ind', 'post', 'pre', 'dsp'):
            s.add(('d' if ea[0] == 'd' else 'a', ea[1]))
        if ea[0] == 'idx':
            s.add(('a', ea[1]))
            s.add((ea[3], ea[4]))
        return s

    # ------------------------------------------------------------------ compare helpers
    def emit_cmp(self, ty, pred, a, b):
        """emit compare for icmp operands; returns condition code name (taken when pred true)"""
        sz = szl(ty)
        cc = PRED_CC[pred]
        xa = self.val(a, ty)
        xb = self.val(b, ty)
        if xa[0] == 'c' and xb[0] != 'c':
            xa, xb = xb, xa
            cc = M.CC_SWAP[cc]
        # compare with zero
        if xb[0] == 'c' and xb[1] == 0 and xa[0] in ('r',):
            la = xa[1]
            if la[0] == 'a':
                if sz == 'l':
                    self.emit(M.move('l', ('a', la[1]), ('d', 0)))     # sets flags
                    return cc
                self.emit(M.move('l', ('a', la[1]), ('d', 0)))
                self.emit(self.tst(sz, ('d', 0)))
                return cc
            self.emit(self.tst(sz, self.loc_ea(la, sz)))
            return cc
        if xa[0] == 'r' and xa[1][0] == 'd':
            da = xa[1][1]
        elif xb[0] == 'c' and xa[0] == 'r' and xa[1][0] == 's':
            self.emit(M.alu_imm('cmp', sz, xb[1], self.loc_ea(xa[1], sz)))
            return cc
        else:
            if xa[0] == 'ae':
                self.mov_val(('d', 0), a, ty)
            else:
                self.mov_val(('d', 0), a, ty)
            da = 0
        if xb[0] == 'c':
            self.emit(M.alu_imm('cmp', sz, xb[1], ('d', da)))
        elif xb[0] == 'g':
            self.emit(M.alu_imm('cmp', 'l', ('sym', self.sym(xb[1]), xb[2]), ('d', da)))
        elif xb[0] == 'ae':
            ea = self.emit_ea(xb[1])
            self.emit(M.lea(ea, 0))
            self.emit(M.alu_to_dn('cmp', 'l', ('a', 0), da))
        else:
            lb = xb[1]
            if lb[0] == 'a' and sz == 'b':
                self.emit(M.move('l', ('a', lb[1]), ('d', 1)))
                self.emit(M.alu_to_dn('cmp', sz, ('d', 1), da))
            else:
                self.emit(M.alu_to_dn('cmp', sz, self.loc_ea(lb, sz), da))
        return cc

    def mask_dn(self, dn, w):
        if w >= 32:
            return
        self.emit(M.alu_imm('and', 'l', mask(w), ('d', dn)))

    # ------------------------------------------------------------------ instruction emission
    def result_reg(self, ins):
        """(target data register, needs_store_to_loc)"""
        loc = self.loc.get(ins.dst)
        if loc is not None and loc[0] == 'd':
            return loc[1], False
        return 0, True

    def finish_result(self, ins, tmp_reg_used):
        """store d0 (or tmp) result into the destination location if needed"""
        loc = self.loc.get(ins.dst)
        if loc is None:
            return
        if loc[0] == 'd':
            if loc[1] != tmp_reg_used:
                self.emit(M.move('l', ('d', tmp_reg_used), ('d', loc[1])))
        elif loc[0] == 'a':
            self.emit(M.move('l', ('d', tmp_reg_used), ('a', loc[1])))
        else:
            self.emit(M.move('l', ('d', tmp_reg_used), self.loc_ea(loc)))

    def emit_binop(self, ins):
        op = ins.op
        ty = ins.ty
        w = width(ty)
        a, b = ins.ops
        loc = self.loc.get(ins.dst)
        if loc is None:
            return
        comm = op in ('add', 'and', 'or', 'xor', 'mul')
        xa, xb = self.val(a, ty), self.val(b, ty)
        if comm and xa[0] == 'c' and xb[0] != 'c':
            a, b = b, a
            xa, xb = xb, xa
        T = loc[1] if loc[0] == 'd' else 0
        if op in ('udiv', 'sdiv', 'urem', 'srem'):
            return self.emit_div(ins)
        if op == 'mul':
            return self.emit_mul(ins, xa, xb, a, b, T, loc)
        if op in ('shl', 'lshr', 'ashr'):
            return self.emit_shift(ins, xa, xb, a, b, T, loc)
        # T must not alias b's register (unless equal to a's)
        if xb[0] == 'r' and xb[1] == ('d', T) and not (xa[0] == 'r' and xa[1] == ('d', T)):
            if comm:
                a, b = b, a
                xa, xb = xb, xa
            else:
                T = 0
        # load a into T
        if not (xa[0] == 'r' and xa[1] == ('d', T)):
            self.mov_val(('d', T), a, ty)
        xb2 = xb
        if xb[0] == 'c':
            v = xb[1]
            sv = sext32(v) if w >= 32 else v
            if op == 'add' and w >= 32 and -128 <= sext32(v) <= 127 and 1 <= sext32(v) <= 8:
                self.emit(M.addq('add', 'l', sext32(v), ('d', T)))
            elif op == 'sub' and 1 <= sext32(v) <= 8 and w >= 32:
                self.emit(M.addq('sub', 'l', sext32(v), ('d', T)))
            elif op == 'add' and w >= 32 and 1 <= (-sext32(v)) <= 8:
                self.emit(M.addq('sub', 'l', -sext32(v), ('d', T)))
            else:
                self.emit(M.alu_imm({'add': 'add', 'sub': 'sub', 'and': 'and', 'or': 'or', 'xor': 'eor'}[op],
                                    'l', v if op != 'and' or w >= 32 else v, ('d', T)))
        elif xb[0] == 'g':
            self.emit(M.alu_imm({'add': 'add', 'sub': 'sub', 'and': 'and', 'or': 'or', 'xor': 'eor'}[op],
                                'l', ('sym', self.sym(xb[1]), xb[2]), ('d', T)))
        else:
            lb = xb[1]
            if op == 'xor':
                if lb[0] == 'd':
                    self.emit(M.alu_from_dn('eor', 'l', lb[1], ('d', T)))
                else:
                    self.emit(M.move('l', self.loc_ea(lb), ('d', 1)))
                    self.emit(M.alu_from_dn('eor', 'l', 1, ('d', T)))
            elif lb[0] == 'a' and op in ('and', 'or'):
                self.emit(M.move('l', ('a', lb[1]), ('d', 1)))
                self.emit(M.alu_to_dn(op, 'l', ('d', 1), T))
            else:
                self.emit(M.alu_to_dn(op, 'l', self.loc_ea(lb), T))
        if op in ('add', 'sub') and w < 32 and id(ins) not in self.nocanon:
            self.mask_dn(T, w)
        self.store_result(ins, T)

    def store_result(self, ins, T):
        loc = self.loc[ins.dst]
        if loc[0] == 'd' and loc[1] == T:
            return
        self.finish_result(ins, T)

    def emit_shift(self, ins, xa, xb, a, b, T, loc):
        op = ins.op
        ty = ins.ty
        w = width(ty)
        kind = {'shl': 'lsl', 'lshr': 'lsr', 'ashr': 'asr'}[op]
        if xb[0] == 'r' and xb[1] == ('d', T) and not (xa[0] == 'r' and xa[1] == ('d', T)):
            T = 0
        if not (xa[0] == 'r' and xa[1] == ('d', T)):
            self.mov_val(('d', T), a, ty)
        if op == 'ashr' and w < 32:
            # sign-extend first
            if w <= 8:
                self.emit(M.ext('w', T))
            self.emit(M.ext('l', T))
        if xb[0] == 'c':
            k = xb[1] & 63
            if k >= 32:
                k = 31
            if T == 0 and k > 8:
                self.shift_const(kind, 0, k)
            elif k == 16 and kind == 'lsl':
                self.emit(M.swap(T))
                self.emit(M.unary('clr', 'w', ('d', T)))
            elif k == 16 and kind == 'lsr':
                self.emit(M.unary('clr', 'w', ('d', T)))
                self.emit(M.swap(T))
            else:
                self.shift_const(kind, T, k)
        else:
            lb = xb[1]
            self.emit(M.move('l', self.loc_ea(lb), ('d', 1)))
            self.emit(M.shift(kind, 'l', ('d', 1), T))
        if op == 'shl' and w < 32 and id(ins) not in self.nocanon:
            self.mask_dn(T, w)
        elif op == 'ashr' and w < 32:
            self.mask_dn(T, w)
        self.store_result(ins, T)

    def emit_mul(self, ins, xa, xb, a, b, T, loc):
        ty = ins.ty
        w = width(ty)
        if xb[0] == 'c':
            c = xb[1] & mask(w)
            sc = sext32(c) if w >= 32 else c
            if c == 0:
                self.mov_imm(('d', T), 0)
                self.store_result(ins, T)
                return
            if sc > 0 and sc & (sc - 1) == 0:
                if not (xa[0] == 'r' and xa[1] == ('d', T)):
                    self.mov_val(('d', T), a, ty)
                self.shift_const('lsl', T, sc.bit_length() - 1)
                if w < 32 and id(ins) not in self.nocanon:
                    self.mask_dn(T, w)
                self.store_result(ins, T)
                return
            if sc > 0 and bin(sc).count('1') <= 3 and sc < (1 << 20):
                self.mov_val(('d', 1), a, ty)
                bits = [i for i in range(sc.bit_length()) if (sc >> i) & 1][::-1]
                self.emit(M.move('l', ('d', 1), ('d', T)))
                prev = bits[0]
                for bp in bits[1:]:
                    self.shift_const('lsl', T, prev - bp)
                    self.emit(M.alu_to_dn('add', 'l', ('d', 1), T))
                    prev = bp
                self.shift_const('lsl', T, prev)
                if w < 32 and id(ins) not in self.nocanon:
                    self.mask_dn(T, w)
                self.store_result(ins, T)
                return
        # 16x16 -> 32 when both operands are known to fit in 16 bits (unsigned)
        if self.known_bits(a) <= 16 and self.known_bits(b) <= 16:
            if xb[0] == 'r' and xb[1] == ('d', T) and not (xa[0] == 'r' and xa[1] == ('d', T)):
                a, b = b, a
                xa, xb = xb, xa
            if not (xa[0] == 'r' and xa[1] == ('d', T)):
                self.mov_val(('d', T), a, ty)
            if xb[0] == 'c':
                self.emit(M.muldiv('mulu', ('imm', xb[1] & 0xFFFF), T))
            else:
                lb = xb[1]
                if lb[0] == 's':
                    self.emit(M.muldiv('mulu', self.loc_ea(lb, 'w'), T))
                else:
                    self.emit(M.muldiv('mulu', self.loc_ea(lb), T))
            if w < 32 and id(ins) not in self.nocanon:
                self.mask_dn(T, w)
            self.store_result(ins, T)
            return
        # general: call __mulsi3
        self.emit_libcall(ins, '__mulsi3', [a, b], mask_w=w if w < 32 and id(ins) not in self.nocanon else 0)

    def known_bits(self, v):
        """upper bound on the number of significant bits of an unsigned value"""
        if v[0] == 'c':
            return max(1, (v[1] & 0xFFFFFFFF).bit_length())
        if v[0] != 'r':
            return 32
        d = self.defs.get(v[1])
        if isinstance(d, tuple):
            t = self.types[v[1]]
            return min(width(t), 32) if width(t) < 32 else 32
        if d.op in ('zext',):
            return width(d.x['sty'])
        if d.op == 'load':
            return width(d.ty)
        if d.op == 'icmp':
            return 1
        if d.op == 'and':
            return min(self.known_bits(d.ops[0]), self.known_bits(d.ops[1]))
        if d.op == 'trunc':
            return width(d.ty)
        if d.op == 'lshr' and d.ops[1][0] == 'c':
            return max(1, self.known_bits(d.ops[0]) - d.ops[1][1])
        if d.op in ('add', 'or', 'xor') and d.ty[0] == 'i' and d.ty[1] < 32:
            return d.ty[1]
        return 32

    def emit_div(self, ins):
        op = ins.op
        ty = ins.ty
        w = width(ty)
        a, b = ins.ops
        xb = self.val(b, ty)
        if xb[0] == 'c':
            c = xb[1] & mask(w)
            if c and c & (c - 1) == 0 and op in ('udiv', 'urem'):
                loc = self.loc.get(ins.dst)
                if loc is None:
                    return
                T = loc[1] if loc[0] == 'd' else 0
                xa = self.val(a, ty)
                if not (xa[0] == 'r' and xa[1] == ('d', T)):
                    self.mov_val(('d', T), a, ty)
                if op == 'udiv':
                    self.shift_const('lsr', T, c.bit_length() - 1)
                else:
                    if c - 1 <= 0xFFFFFFFF:
                        self.emit(M.alu_imm('and', 'l', c - 1, ('d', T)))
                self.store_result(ins, T)
                return
        name = {'udiv': '__udivsi3', 'sdiv': '__divsi3', 'urem': '__umodsi3', 'srem': '__modsi3'}[op]
        if op in ('sdiv', 'srem') and w < 32:
            raise IRError("narrow signed division not supported")
        self.emit_libcall(ins, name, [a, b])

    def emit_libcall(self, ins, name, args, mask_w=0):
        ty = ins.ty
        for v in reversed(args):
            self.push_val(v, ty)
        self.emit(M.jsr(('abs', name, 0)))
        self.emit(M.addq('add', 'l', 4 * len(args), ('a', 7)))
        if mask_w:
            self.mask_dn(0, mask_w)
        self.finish_result(ins, 0)

    def push_val(self, v, ty):
        x = self.val(v, ty)
        k = x[0]
        if k == 'c':
            self.emit(M.move('l', ('imm', x[1]), ('pre', 7)))
        elif k == 'g':
            self.emit(M.move('l', ('imm', ('sym', self.sym(x[1]), x[2])), ('pre', 7)))
        elif k == 'r':
            self.emit(M.move('l', self.loc_ea(x[1]), ('pre', 7)))
        elif k == 'ae':
            ea = self.emit_ea(x[1])
            self.emit(M.pea(ea))

    # ---- memory
    def emit_load(self, ins):
        loc = self.loc.get(ins.dst)
        if loc is None:
            # unused load: volatile loads must still happen
            loc = ('d', 0)
        ty = ins.ty
        w = width(ty) if ty[0] != 'ptr' else 32
        sz = 'b' if w <= 8 else 'w' if w <= 16 else 'l'
        ea = self.emit_ea_of_ptr(ins.ops[0])
        regs = self.ea_regs(ea)
        if sz == 'l':
            if loc[0] == 'd':
                self.emit(M.move('l', ea, ('d', loc[1])))
            elif loc[0] == 'a':
                self.emit(M.move('l', ea, ('a', loc[1])))
            else:
                self.emit(M.move('l', ea, self.loc_ea(loc)))
            return
        T = loc[1] if loc[0] == 'd' else 0
        if ('d', T) in regs:
            T = 0
        self.emit(M.moveq(0, T))
        self.emit(M.move(sz, ea, ('d', T)))
        self.store_result_loc(loc, T)

    def store_result_loc(self, loc, T):
        if loc[0] == 'd':
            if loc[1] != T:
                self.emit(M.move('l', ('d', T), ('d', loc[1])))
        elif loc[0] == 'a':
            self.emit(M.move('l', ('d', T), ('a', loc[1])))
        else:
            self.emit(M.move('l', ('d', T), self.loc_ea(loc)))

    def emit_ea_of_ptr(self, v):
        return self.emit_ea(self.ae_of(v))

    @staticmethod
    def tst(sz, ea):
        # tst An does not exist on the 68000: compare with 0 instead
        if ea[0] == 'a':
            return M.adda('cmp', ('imm', 0), ea[1])
        return M.unary('tst', sz, ea)

    @staticmethod
    def ea_off(ea, n):
        k = ea[0]
        if k == 'ind':
            return ('dsp', ea[1], n)
        if k == 'dsp':
            return ('dsp', ea[1], ea[2] + n)
        if k == 'idx':
            return ('idx', ea[1], ea[2] + n) + tuple(ea[3:])
        if k == 'abs':
            return ('abs', ea[1], ea[2] + n)
        raise IRError(f"cannot offset {ea}")

    def emit_store(self, ins):
        ty = ins.ty
        if ty[0] == 'i' and ty[1] == 64:
            v, p = ins.ops
            if v[0] != 'c':
                raise IRError("i64 store of non-constant")
            ea = self.emit_ea_of_ptr(p)
            self.emit(M.move('l', ('imm', (v[1] >> 32) & 0xFFFFFFFF), ea))
            self.emit(M.move('l', ('imm', v[1] & 0xFFFFFFFF), self.ea_off(ea, 4)))
            return
        w = width(ty)
        sz = 'b' if w <= 8 else 'w' if w <= 16 else 'l'
        v, p = ins.ops
        x = self.val(v, ty)
        ea = self.emit_ea_of_ptr(p)
        if x[0] == 'c':
            self.emit(M.move(sz, ('imm', x[1]), ea))
        elif x[0] == 'g':
            self.emit(M.move('l', ('imm', ('sym', self.sym(x[1]), x[2])), ea))
        elif x[0] == 'ae':
            raise IRError("store of folded pointer")
        else:
            lv = x[1]
            if lv[0] == 's':
                if sz == 'l':
                    self.emit(M.move('l', self.loc_ea(lv), ea))
                else:
                    self.emit(M.move(sz, self.loc_ea(lv, sz), ea))
            elif lv[0] == 'a':
                if sz != 'l':
                    raise IRError("narrow store of pointer")
                self.emit(M.move('l', ('a', lv[1]), ea))
            else:
                self.emit(M.move(sz, ('d', lv[1]), ea))

    # ---- casts etc
    def emit_cast(self, ins):
        op = ins.op
        loc = self.loc.get(ins.dst)
        if loc is None:
            return
        v = ins.ops[0]
        sty = ins.x['sty']
        dty = ins.ty
        T = loc[1] if loc[0] == 'd' else 0
        x = self.val(v, sty)
        if op in ('ptrtoint', 'inttoptr', 'bitcast', 'zext'):
            self.mov_val(loc, v, sty)
            return
        if op == 'trunc':
            if not (x[0] == 'r' and x[1] == ('d', T)):
                self.mov_val(('d', T), v, sty)
            if width(dty) < width(sty) and id(ins) not in self.nocanon:
                self.mask_dn(T, width(dty))
            self.store_result(ins, T)
            return
        if op == 'sext':
            sw = width(sty)
            if x[0] == 'c':
                val = x[1] & mask(sw)
                if val & (1 << (sw - 1)):
                    val -= 1 << sw
                self.mov_val(loc, ('c', val & mask(width(dty))), dty)
                return
            if not (x[0] == 'r' and x[1] == ('d', T)):
                self.mov_val(('d', T), v, sty)
            if sw == 1:
                self.emit(M.unary('neg', 'l', ('d', T)))
            elif sw <= 8:
                self.emit(M.ext('w', T))
                self.emit(M.ext('l', T))
            else:
                self.emit(M.ext('l', T))
            if width(dty) < 32:
                self.mask_dn(T, width(dty))
            self.store_result(ins, T)
            return
        raise IRError(f"cast {op}")

    def emit_icmp_value(self, ins):
        loc = self.loc.get(ins.dst)
        if loc is None:
            return
        ty = ins.ty
        cc = self.emit_cmp(ty, ins.x['pred'], ins.ops[0], ins.ops[1])
        T = loc[1] if loc[0] == 'd' else 0
        self.emit(M.scc(cc, ('d', T)))
        self.emit(M.alu_imm('and', 'l', 1, ('d', T)))
        self.store_result(ins, T)

    def cond_code(self, c):
        if c[0] == 'r':
            d = self.defs.get(c[1])
            if isinstance(d, Inst) and id(d) in self.fused:
                return self.emit_cmp(d.ty, d.x['pred'], d.ops[0], d.ops[1])
        return None

    def emit_select(self, ins, cond_cc=None):
        loc = self.loc.get(ins.dst)
        if loc is None:
            return
        c, a, b = ins.ops
        ty = ins.ty
        cond_cc = self.cond_code(c)
        if cond_cc is None:
            xc = self.val(c, ('i', 1))
            if xc[0] == 'c':
                self.mov_val(loc, a if xc[1] & 1 else b, ty)
                return
            self.emit(self.tst('l', self.loc_ea(xc[1])))
            cond_cc = 'ne'
        lend = self.newlabel()
        lelse = self.newlabel()
        self.emit(M.bcc(M.CC_INV[cond_cc], lelse))
        self.mov_val(loc, a, ty)
        self.emit(M.bcc('ra', lend))
        self.place(lelse)
        self.mov_val(loc, b, ty)
        self.place(lend)

    def emit_minmax(self, ins, kind):
        ty = ins.ty
        a, b = ins.ops[1], ins.ops[2]
        sz = szl(ty)
        loc = self.loc.get(ins.dst)
        if loc is None:
            return
        self.mov_val(('d', 0), a, ty)
        xb = self.val(b, ty)
        if xb[0] == 'c':
            self.emit(M.alu_imm('cmp', sz, xb[1], ('d', 0)))
        elif xb[0] == 'r':
            lb = xb[1]
            if lb[0] == 'a':
                self.emit(M.move('l', ('a', lb[1]), ('d', 1)))
                self.emit(M.alu_to_dn('cmp', sz, ('d', 1), 0))
            else:
                self.emit(M.alu_to_dn('cmp', sz, self.loc_ea(lb, sz), 0))
        else:
            raise IRError("minmax operand")
        keep = {'smax': 'ge', 'smin': 'le', 'umax': 'cc', 'umin': 'ls'}[kind]
        l = self.newlabel()
        self.emit(M.bcc(keep, l))
        self.mov_val(('d', 0), b, ty)
        self.place(l)
        self.store_result_loc(loc, 0)

    def emit_call(self, ins):
        callee = ins.ops[0]
        args = ins.ops[1:]
        atys = ins.x['atys']
        if callee[0] == 'g':
            nm = callee[1]
            if nm.startswith('llvm.'):
                base = nm[len('llvm.'):]
                if base.startswith('lifetime') or base.startswith('dbg') or base.startswith('assume'):
                    return
                m = re.match(r'(smax|smin|umax|umin)\.', base)
                if m:
                    return self.emit_minmax(ins, m.group(1))
                if base.startswith('abs.'):
                    loc = self.loc.get(ins.dst)
                    if loc is None:
                        return
                    self.mov_val(('d', 0), args[0], ins.ty)
                    l = self.newlabel()
                    self.emit(self.tst('l', ('d', 0)))
                    self.emit(M.bcc('pl', l))
                    self.emit(M.unary('neg', 'l', ('d', 0)))
                    self.place(l)
                    self.store_result_loc(loc, 0)
                    return
                if base.startswith('memcpy') or base.startswith('memmove') or base.startswith('memset'):
                    fn = 'memcpy' if base.startswith('memcpy') else 'memmove' if base.startswith('memmove') else 'memset'
                    for v, t in reversed(list(zip(args[:3], atys[:3]))):
                        self.push_val(v, t)
                    self.emit(M.jsr(('abs', fn, 0)))
                    self.emit(M.lea(('dsp', 7, 12), 7))
                    return
                raise IRError(f"unsupported intrinsic {nm}")
        for v, t in reversed(list(zip(args, atys))):
            self.push_val(v, t)
        if callee[0] == 'g':
            self.emit(M.jsr(('abs', self.sym(callee[1]), 0)))
        else:
            x = self.val(callee, PTR)
            self.mov_val(('a', 0), callee, PTR)
            self.emit(M.jsr(('ind', 0)))
        n = len(args)
        if n:
            if n <= 2:
                self.emit(M.addq('add', 'l', 4 * n, ('a', 7)))
            else:
                self.emit(M.lea(('dsp', 7, 4 * n), 7))
        if ins.dst and self.loc.get(ins.dst) is not None:
            self.store_result_loc(self.loc[ins.dst], 0)

    def emit_asm(self, ins):
        text = ins.x['text']
        for stmt in re.split(r'[\n;]', text):
            stmt = stmt.strip()
            if not stmt:
                continue
            m = re.match(r'\.(short|word|long)\s+(.*)$', stmt)
            if not m:
                raise IRError(f"unsupported asm: {stmt}")
            for part in m.group(2).split(','):
                part = part.strip()
                if m.group(1) == 'long':
                    if re.fullmatch(r'-?(0x[0-9a-fA-F]+|\d+)', part):
                        self.emit([('l', None, int(part, 0) & 0xFFFFFFFF)])
                    else:
                        self.emit([('l', self.sym(part), 0)])
                else:
                    self.emit([int(part, 0) & 0xFFFF])

    # ------------------------------------------------------------------ phi copies
    def edge_moves(self, frm, to):
        moves = []
        for ins in self.blocks[to].insts:
            if ins.op != 'phi':
                break
            if id(ins) in self.dead:
                continue
            for v, lab in ins.x['inc']:
                if lab == frm:
                    moves.append((self.loc[ins.dst], v, ins.ty))
        return moves

    def edge_code(self, frm, to):
        mv = self.edge_moves(frm, to)
        if mv:
            self.emit_parallel_safe(mv)

    def emit_parallel_safe(self, moves):
        """parallel copy; moves = [(dst_loc, value, ty)]"""
        pend = []
        for dst, v, ty in moves:
            x = self.val(v, ty)
            if x[0] == 'r' and x[1] == dst:
                continue
            pend.append({'dst': dst, 'v': v, 'ty': ty, 'src': x[1] if x[0] == 'r' else None})
        while pend:
            emitted = False
            for m in list(pend):
                if not any(o is not m and o['src'] == m['dst'] for o in pend):
                    if m['v'][0] == 'tmp':
                        self.mov_loc_loc(m['dst'], m['v'][1])
                    else:
                        self.mov_val(m['dst'], m['v'], m['ty'])
                    pend.remove(m)
                    emitted = True
            if not emitted:
                m = pend[0]
                src = m['src']
                tmp = ('a', 1) if src[0] == 'a' else ('d', 1)
                self.mov_loc_loc(tmp, src)
                for o in pend:
                    if o['src'] == src:
                        o['src'] = tmp
                        o['v'] = ('tmp', tmp)

    # ------------------------------------------------------------------ terminators / blocks
    def emit_terminator(self, b, ins, nxt):
        op = ins.op
        if op == 'br':
            t = ins.x['t']
            self.edge_code(b.name, t)
            if t != nxt:
                self.emit(M.bcc('ra', self.label(t)))
        elif op == 'cbr':
            t, fl = ins.x['t'], ins.x['f']
            c = ins.ops[0]
            cc = self.cond_code(c)
            if cc is None:
                xc = self.val(c, ('i', 1))
                if xc[0] == 'c':
                    tgt = t if xc[1] & 1 else fl
                    self.edge_code(b.name, tgt)
                    if tgt != nxt:
                        self.emit(M.bcc('ra', self.label(tgt)))
                    return
                self.emit(self.tst('l', self.loc_ea(xc[1])))
                cc = 'ne'
            tm = self.edge_moves(b.name, t)
            fm = self.edge_moves(b.name, fl)
            if not tm and not fm:
                if t == nxt:
                    self.emit(M.bcc(M.CC_INV[cc], self.label(fl)))
                else:
                    self.emit(M.bcc(cc, self.label(t)))
                    if fl != nxt:
                        self.emit(M.bcc('ra', self.label(fl)))
            else:
                ls = self.newlabel()
                self.emit(M.bcc(cc, ls))
                self.emit_parallel_safe(fm)
                self.emit(M.bcc('ra', self.label(fl)))
                self.place(ls)
                self.emit_parallel_safe(tm)
                if t != nxt:
                    self.emit(M.bcc('ra', self.label(t)))
        elif op == 'switch':
            v = ins.ops[0]
            ty = ins.ty
            sz = szl(ty)
            dn = self.into_dreg(v, ty, 0)
            for cval, lab in ins.x['cases']:
                skip = self.newlabel()
                self.emit(M.alu_imm('cmp', sz, cval & mask(width(ty)), ('d', dn)))
                self.emit(M.bcc('ne', skip))
                self.edge_code(b.name, lab)
                self.emit(M.bcc('ra', self.label(lab)))
                self.place(skip)
            d = ins.x['dflt']
            self.edge_code(b.name, d)
            if d != nxt:
                self.emit(M.bcc('ra', self.label(d)))
        elif op == 'ret':
            if ins.ops:
                self.mov_val(('d', 0), ins.ops[0], ins.ty)
            self.emit_epilogue()
        elif op == 'unreachable':
            l = self.newlabel()
            self.place(l)
            self.emit(M.bcc('ra', l))
        else:
            raise IRError(f"terminator {op}")

    def emit_epilogue(self):
        if self.used_regs:
            self.emit(M.movem_from_post(self.used_regs))
        self.emit(M.unlk(6))
        self.emit(M.rts())

    # ------------------------------------------------------------------ driver
    def generate(self):
        f = self.f
        self.analyse()
        if f.naked:
            self.place(self.fname)
            for b in f.blocks:
                for ins in b.insts:
                    if ins.op == 'asm':
                        self.emit_asm(ins)
            return self.code
        self.allocate()
        self.place(self.fname)
        self.emit(M.link(6, -self.frame))
        if self.used_regs:
            self.emit(M.movem_to_pre(self.used_regs))
        for i, (n, t) in enumerate(f.params):
            loc = self.loc.get(n)
            if loc is not None and loc[0] != 's':
                self.emit(M.move('l', ('dsp', 6, 8 + 4 * i), (loc[0], loc[1])))
        blocks = f.blocks
        for bi, b in enumerate(blocks):
            nxt = blocks[bi + 1].name if bi + 1 < len(blocks) else None
            self.place(self.label(b.name))
            lst = self.emit_list[b.name]
            for k, ins in enumerate(lst):
                self.emit_inst(b, ins, nxt, lst, k)
        return self.code

    def emit_inst(self, b, ins, nxt, lst, k):
        op = ins.op
        if op == 'phi':
            return
        if op in ('br', 'cbr', 'switch', 'ret', 'unreachable'):
            self.emit_terminator(b, ins, nxt)
            return
        if op in ('add', 'sub', 'mul', 'and', 'or', 'xor', 'shl', 'lshr', 'ashr', 'udiv', 'sdiv', 'urem', 'srem'):
            return self.emit_binop(ins)
        if op == 'icmp':
            return self.emit_icmp_value(ins)
        if op == 'select':
            return self.emit_select(ins)
        if op in ('zext', 'sext', 'trunc', 'ptrtoint', 'inttoptr', 'bitcast'):
            return self.emit_cast(ins)
        if op == 'copy':
            loc = self.loc.get(ins.dst)
            if loc is not None:
                self.mov_val(loc, ins.ops[0], ins.ty)
            return
        if op == 'gep':
            loc = self.loc.get(ins.dst)
            if loc is None:
                return
            ae = self.ae_of(('r', ins.dst)) if False else None
            b0, c0, t0 = self.ae_of(ins.ops[0])
            c2, t2 = gep_walk(self.mod, ins.x['basety'], ins.ops[1:])
            ea = self.emit_ea((b0, c0 + c2, t0 + t2))
            if loc[0] == 'a':
                self.emit(M.lea(ea, loc[1]))
            else:
                self.emit(M.lea(ea, 0))
                self.emit(M.move('l', ('a', 0), self.loc_ea(loc)))
            return
        if op == 'load':
            return self.emit_load(ins)
        if op == 'store':
            return self.emit_store(ins)
        if op == 'call':
            return self.emit_call(ins)
        if op == 'asm':
            return self.emit_asm(ins)
        raise IRError(f"emit: unsupported {op}")
