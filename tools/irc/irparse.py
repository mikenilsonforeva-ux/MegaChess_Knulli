"""
irparse.py - parser for the subset of textual LLVM IR that clang emits for freestanding 32-bit C.

Values:   ('r', name)            virtual register / argument
          ('c', int)             integer constant (null / undef / poison / true / false are folded to ints)
          ('g', name, offset)    address of a global/function (+ constant byte offset)
Types:    ('i', bits) ('ptr',) ('void',) ('arr', n, T) ('st', [T...], packed)
"""
import re

PTR = ('ptr',)
VOID = ('void',)


class IRError(Exception):
    pass


# --------------------------------------------------------------------------- tokenizer
TOK = re.compile(r'''
 \s*(?:
  (?P<str>c?"(?:[^"\\]|\\.)*")
 |(?P<loc>%(?:"[^"]*"|[-\w$.]+))
 |(?P<glob>@(?:"[^"]*"|[-\w$.]+))
 |(?P<num>-?0x[0-9a-fA-F]+|-?\d+)
 |(?P<word>[A-Za-z_][\w.]*)
 |(?P<punct>\.\.\.|[,=()\[\]{}<>*:!#])
 )''', re.X)


def tokenize(s):
    out = []
    pos = 0
    s = s.rstrip()
    while pos < len(s):
        m = TOK.match(s, pos)
        if not m or m.end() == pos:
            if s[pos:].strip() == '':
                break
            raise IRError(f"cannot tokenize at: {s[pos:pos+40]!r}")
        pos = m.end()
        k = m.lastgroup
        v = m.group(k)
        if k == 'num':
            v = int(v, 0)
        out.append((k, v))
    return out


def decode_cstr(tok):
    """c"..." / "..." token -> bytes"""
    s = tok[2:-1] if tok.startswith('c"') else tok[1:-1]
    out = bytearray()
    i = 0
    while i < len(s):
        ch = s[i]
        if ch == '\\':
            if s[i + 1] == '\\':
                out.append(0x5C); i += 2
            else:
                out.append(int(s[i + 1:i + 3], 16)); i += 3
        else:
            out.append(ord(ch)); i += 1
    return bytes(out)


# --------------------------------------------------------------------------- types / layout
class Module:
    def __init__(self, name):
        self.name = name
        self.types = {}        # '%struct.X' -> type
        self.globals = {}      # name -> Global
        self.funcs = {}        # name -> Func
        self.decls = set()
        self.attr_groups = {}  # id -> set(words)
        self.order = []        # function names in definition order


def resolve(mod, ty):
    while ty[0] == 'named':
        ty = mod.types[ty[1]]
    return ty


def sizeof(mod, ty):
    ty = resolve(mod, ty)
    k = ty[0]
    if k == 'i':
        b = ty[1]
        return 1 if b <= 8 else 2 if b <= 16 else 4 if b <= 32 else 8
    if k == 'ptr':
        return 4
    if k == 'arr':
        return ty[1] * sizeof(mod, ty[2])
    if k == 'st':
        off = 0
        al = 1
        for f in ty[1]:
            fa = 1 if ty[2] else alignof(mod, f)
            off = (off + fa - 1) // fa * fa
            off += sizeof(mod, f)
            al = max(al, fa)
        return (off + al - 1) // al * al
    if k == 'void':
        return 0
    raise IRError(f"sizeof {ty}")


def alignof(mod, ty):
    ty = resolve(mod, ty)
    k = ty[0]
    if k == 'i':
        b = ty[1]
        return 1 if b <= 8 else 2   # datalayout: i16:16, i32:16
    if k == 'ptr':
        return 2
    if k == 'arr':
        return alignof(mod, ty[2])
    if k == 'st':
        if ty[2]:
            return 1
        return max([alignof(mod, f) for f in ty[1]] or [1])
    return 1


def field_offset(mod, st, idx):
    st = resolve(mod, st)
    off = 0
    for i, f in enumerate(st[1]):
        fa = 1 if st[2] else alignof(mod, f)
        off = (off + fa - 1) // fa * fa
        if i == idx:
            return off, f
        off += sizeof(mod, f)
    raise IRError("bad struct index")


def gep_walk(mod, basety, idxs):
    """idxs: list of values; returns (const_offset, [(value, scale)])"""
    const = 0
    var = []
    cur = basety
    for n, ix in enumerate(idxs):
        if n == 0:
            sc = sizeof(mod, cur)
            if ix[0] == 'c':
                const += sext32(ix[1]) * sc
            else:
                var.append((ix, sc))
            continue
        r = resolve(mod, cur)
        if r[0] == 'arr':
            sc = sizeof(mod, r[2])
            if ix[0] == 'c':
                const += sext32(ix[1]) * sc
            else:
                var.append((ix, sc))
            cur = r[2]
        elif r[0] == 'st':
            if ix[0] != 'c':
                raise IRError("variable struct index")
            off, ft = field_offset(mod, r, ix[1])
            const += off
            cur = ft
        else:
            raise IRError(f"gep into {r}")
    return const, var


def sext32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


# --------------------------------------------------------------------------- IR data classes
class Inst:
    __slots__ = ('op', 'dst', 'ty', 'ops', 'x', 'idx')

    def __init__(self, op, dst=None, ty=None, ops=None, **x):
        self.op = op
        self.dst = dst
        self.ty = ty
        self.ops = ops or []
        self.x = x
        self.idx = -1

    def __repr__(self):
        return f"<{self.dst} = {self.op} {self.ty} {self.ops} {self.x}>"


class Block:
    def __init__(self, name):
        self.name = name
        self.insts = []     # includes terminator as the last element


class Func:
    def __init__(self, name):
        self.name = name
        self.params = []    # [(name, ty)]
        self.ret = VOID
        self.blocks = []
        self.naked = False
        self.internal = False
        self.section = None


class Global:
    def __init__(self, name):
        self.name = name
        self.ty = None
        self.init = None     # Const or None (declaration)
        self.const = False
        self.internal = False
        self.section = None
        self.align = 1


class Const:
    """typed constant: val is int | ('g',name,off) | list[Const] | bytes | 'zero'"""
    def __init__(self, ty, val):
        self.ty = ty
        self.val = val


ATTRS = {'noundef', 'zeroext', 'signext', 'nonnull', 'noalias', 'nocapture', 'readonly', 'writeonly',
         'readnone', 'returned', 'inreg', 'byval', 'sret', 'align', 'dereferenceable',
         'dereferenceable_or_null', 'nofree', 'captures', 'range', 'swiftself', 'immarg', 'noext',
         'initializes', 'dead_on_unwind', 'writable', 'nest', 'preallocated', 'inalloca', 'allocalign',
         'allocptr', 'elementtype', 'noundef', 'nofpclass', 'dso_local', 'dso_preemptable', 'hidden',
         'protected', 'default', 'local_unnamed_addr', 'unnamed_addr', 'norecurse', 'nounwind',
         'noreturn', 'readnone', 'memory', 'willreturn', 'nosync', 'noinline', 'alwaysinline',
         'inlinehint', 'optsize', 'minsize', 'cold', 'hot', 'speculatable', 'mustprogress', 'nonlazybind',
         'uwtable', 'noredzone', 'naked', 'optnone', 'argmemonly', 'inaccessiblememonly',
         'strictfp', 'nobuiltin', 'builtin', 'returns_twice', 'fastcc', 'ccc', 'coldcc', 'cc'}


class Parser:
    def __init__(self, toks):
        self.t = toks
        self.p = 0

    def peek(self, k=0):
        i = self.p + k
        return self.t[i] if i < len(self.t) else (None, None)

    def next(self):
        if self.p >= len(self.t):
            raise IRError("unexpected end of line")
        v = self.t[self.p]
        self.p += 1
        return v

    def at(self, text):
        return self.peek()[1] == text

    def accept(self, text):
        if self.peek()[1] == text and self.peek()[0] in ('word', 'punct'):
            self.p += 1
            return True
        return False

    def expect(self, text):
        k, v = self.next()
        if v != text:
            raise IRError(f"expected {text!r}, got {v!r} (tokens {self.t[max(0,self.p-6):self.p+4]})")

    def skip_balanced(self):
        """at '(' : skip to matching ')'"""
        depth = 0
        while True:
            k, v = self.next()
            if k == 'punct' and v == '(':
                depth += 1
            elif k == 'punct' and v == ')':
                depth -= 1
                if depth == 0:
                    return

    def skip_attrs(self):
        while True:
            k, v = self.peek()
            if k == 'word' and v in ATTRS:
                self.p += 1
                if self.peek()[1] == '(':
                    self.skip_balanced()
                elif v == 'align' and self.peek()[0] == 'num':
                    self.p += 1
            else:
                return

    # ---- types
    def parse_type(self, mod):
        k, v = self.next()
        if k == 'word':
            if v == 'ptr':
                ty = PTR
            elif v == 'void':
                ty = VOID
            elif re.fullmatch(r'i\d+', v):
                ty = ('i', int(v[1:]))
            else:
                raise IRError(f"unsupported type {v}")
        elif k == 'punct' and v == '[':
            n = self.next()[1]
            self.expect('x')
            el = self.parse_type(mod)
            self.expect(']')
            ty = ('arr', n, el)
        elif k == 'punct' and v == '{':
            ty = self._struct_body(mod, False)
        elif k == 'punct' and v == '<':
            self.expect('{')
            ty = self._struct_body(mod, True)
            self.expect('>')
        elif k == 'loc':
            ty = ('named', v)
        else:
            raise IRError(f"bad type token {v!r}")
        return ty

    def _struct_body(self, mod, packed):
        fields = []
        if self.accept('}'):
            return ('st', fields, packed)
        while True:
            fields.append(self.parse_type(mod))
            if self.accept(','):
                continue
            self.expect('}')
            break
        return ('st', fields, packed)

    # ---- values
    def parse_value(self, mod, ty=None):
        k, v = self.next()
        if k == 'loc':
            return ('r', v)
        if k == 'num':
            return ('c', v)
        if k == 'glob':
            return ('g', v[1:].strip('"'), 0)
        if k == 'word':
            if v in ('true',):
                return ('c', 1)
            if v in ('false', 'null', 'undef', 'poison', 'zeroinitializer'):
                return ('c', 0)
            if v == 'getelementptr':
                return self.parse_const_gep(mod)
            if v in ('inttoptr', 'ptrtoint', 'bitcast', 'addrspacecast', 'trunc', 'zext', 'sext'):
                self.expect('(')
                self.parse_type(mod)
                val = self.parse_value(mod)
                self.expect('to')
                tt = self.parse_type(mod)
                self.expect(')')
                if v in ('trunc',) and val[0] == 'c':
                    return ('c', val[1] & ((1 << tt[1]) - 1))
                return val
        raise IRError(f"bad value token {v!r}")

    def parse_const_gep(self, mod):
        while self.peek()[0] == 'word' and self.peek()[1] in ('inbounds', 'nuw', 'nusw', 'inrange'):
            w = self.next()[1]
            if w == 'inrange' and self.peek()[1] == '(':
                self.skip_balanced()
        self.expect('(')
        basety = self.parse_type(mod)
        self.expect(',')
        self.parse_type(mod)                # ptr
        base = self.parse_value(mod)
        idx = []
        while self.accept(','):
            self.parse_type(mod)
            idx.append(self.parse_value(mod))
        self.expect(')')
        if base[0] != 'g':
            raise IRError("constant gep on non-global")
        off, var = gep_walk(mod, basety, idx)
        if var:
            raise IRError("variable constant gep")
        return ('g', base[1], base[2] + off)


# --------------------------------------------------------------------------- instructions
BINOPS = {'add', 'sub', 'mul', 'and', 'or', 'xor', 'shl', 'lshr', 'ashr', 'udiv', 'sdiv', 'urem', 'srem'}
CASTS = {'zext', 'sext', 'trunc', 'ptrtoint', 'inttoptr', 'bitcast'}
FLAGWORDS = {'nuw', 'nsw', 'exact', 'disjoint', 'samesign', 'nneg', 'inbounds', 'nusw', 'volatile',
             'tail', 'musttail', 'notail', 'fast', 'nnan', 'ninf'}


def parse_inst(mod, line):
    toks = tokenize(line)
    P = Parser(toks)
    dst = None
    if P.peek()[0] == 'loc' and P.peek(1)[1] == '=':
        dst = P.next()[1]
        P.next()
    k, op = P.next()
    if k != 'word':
        raise IRError(f"bad instruction: {line}")
    if op in ('tail', 'musttail', 'notail'):
        k, op = P.next()
    while P.peek()[0] == 'word' and P.peek()[1] in FLAGWORDS and op != 'call':
        P.p += 1
    if op in BINOPS:
        ty = P.parse_type(mod)
        a = P.parse_value(mod)
        P.expect(',')
        b = P.parse_value(mod)
        return Inst(op, dst, ty, [a, b])
    if op == 'icmp':
        if P.peek()[1] == 'samesign':
            P.p += 1
        pred = P.next()[1]
        ty = P.parse_type(mod)
        a = P.parse_value(mod)
        P.expect(',')
        b = P.parse_value(mod)
        return Inst('icmp', dst, ty, [a, b], pred=pred)
    if op == 'select':
        P.parse_type(mod)
        c = P.parse_value(mod)
        P.expect(',')
        ty = P.parse_type(mod)
        a = P.parse_value(mod)
        P.expect(',')
        P.parse_type(mod)
        b = P.parse_value(mod)
        return Inst('select', dst, ty, [c, a, b])
    if op in CASTS:
        sty = P.parse_type(mod)
        v = P.parse_value(mod)
        P.expect('to')
        dty = P.parse_type(mod)
        return Inst(op, dst, dty, [v], sty=sty)
    if op == 'freeze':
        ty = P.parse_type(mod)
        v = P.parse_value(mod)
        return Inst('copy', dst, ty, [v])
    if op == 'getelementptr':
        basety = P.parse_type(mod)
        P.expect(',')
        P.parse_type(mod)
        base = P.parse_value(mod)
        idx = []
        while P.accept(','):
            P.parse_type(mod)
            idx.append(P.parse_value(mod))
        return Inst('gep', dst, PTR, [base] + idx, basety=basety)
    if op == 'load':
        ty = P.parse_type(mod)
        P.expect(',')
        P.parse_type(mod)
        p = P.parse_value(mod)
        return Inst('load', dst, ty, [p])
    if op == 'store':
        ty = P.parse_type(mod)
        v = P.parse_value(mod)
        P.expect(',')
        P.parse_type(mod)
        p = P.parse_value(mod)
        return Inst('store', None, ty, [v, p])
    if op == 'phi':
        ty = P.parse_type(mod)
        inc = []
        while True:
            P.expect('[')
            v = P.parse_value(mod)
            P.expect(',')
            lab = P.next()[1]
            P.expect(']')
            inc.append((v, lab))
            if not P.accept(','):
                break
        return Inst('phi', dst, ty, [], inc=inc)
    if op == 'br':
        if P.accept('label'):
            return Inst('br', None, None, [], t=P.next()[1])
        P.parse_type(mod)
        c = P.parse_value(mod)
        P.expect(',')
        P.expect('label')
        t = P.next()[1]
        P.expect(',')
        P.expect('label')
        f = P.next()[1]
        return Inst('cbr', None, None, [c], t=t, f=f)
    if op == 'switch':
        ty = P.parse_type(mod)
        v = P.parse_value(mod)
        P.expect(',')
        P.expect('label')
        dflt = P.next()[1]
        P.expect('[')
        cases = []
        while not P.accept(']'):
            P.parse_type(mod)
            cv = P.parse_value(mod)
            P.expect(',')
            P.expect('label')
            cases.append((cv[1], P.next()[1]))
        return Inst('switch', None, ty, [v], dflt=dflt, cases=cases)
    if op == 'ret':
        ty = P.parse_type(mod)
        if ty == VOID:
            return Inst('ret', None, VOID, [])
        return Inst('ret', None, ty, [P.parse_value(mod)])
    if op == 'unreachable':
        return Inst('unreachable')
    if op == 'alloca':
        ty = P.parse_type(mod)
        n = 1
        while P.accept(','):
            if P.peek()[1] == 'align':
                P.p += 1
                P.next()
            else:
                P.parse_type(mod)
                n = P.next()[1]
        return Inst('alloca', dst, PTR, [], aty=ty, n=n)
    if op == 'call':
        while P.peek()[0] == 'word' and P.peek()[1] in ATTRS | FLAGWORDS:
            P.p += 1
            if P.peek()[1] == '(':
                P.skip_balanced()
        rty = P.parse_type(mod)
        if P.peek()[1] == '(':
            P.skip_balanced()      # explicit function type
        if P.peek()[1] == 'asm':
            P.p += 1
            while P.peek()[0] == 'word':
                P.p += 1
            text = decode_cstr(P.next()[1]).decode('latin1')
            P.expect(',')
            P.next()
            P.expect('(')
            P.expect(')')
            return Inst('asm', dst, rty, [], text=text)
        k, callee = P.next()
        P.expect('(')
        args = []
        if not P.accept(')'):
            while True:
                aty = P.parse_type(mod)
                P.skip_attrs()
                args.append((P.parse_value(mod), aty))
                if P.accept(','):
                    continue
                P.expect(')')
                break
        if k == 'glob':
            tgt = ('g', callee[1:].strip('"'), 0)
        else:
            tgt = ('r', callee)
        return Inst('call', dst, rty, [tgt] + [a for a, _ in args], atys=[t for _, t in args])
    raise IRError(f"unsupported instruction {op!r}: {line.strip()}")


# --------------------------------------------------------------------------- global initialisers
def parse_const(mod, P, ty):
    """parse initializer for type ty (the type tokens are already consumed)"""
    rty = resolve(mod, ty)
    k, v = P.peek()
    if k == 'word' and v == 'zeroinitializer':
        P.p += 1
        return Const(ty, 'zero')
    if k == 'str':
        P.p += 1
        return Const(ty, decode_cstr(v))
    if rty[0] == 'arr':
        P.expect('[')
        items = []
        if not P.accept(']'):
            while True:
                ety = P.parse_type(mod)
                items.append(parse_const(mod, P, ety))
                if P.accept(','):
                    continue
                P.expect(']')
                break
        return Const(ty, items)
    if rty[0] == 'st':
        if rty[2]:
            P.expect('<')
        P.expect('{')
        items = []
        if not P.accept('}'):
            while True:
                ety = P.parse_type(mod)
                items.append(parse_const(mod, P, ety))
                if P.accept(','):
                    continue
                P.expect('}')
                break
        if rty[2]:
            P.expect('>')
        return Const(ty, items)
    val = P.parse_value(mod)
    return Const(ty, val[1] if val[0] == 'c' else val)


def parse_module(path, modname):
    mod = Module(modname)
    lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
    i = 0
    cur_attr_ids = {}
    while i < len(lines):
        ln = lines[i]
        s = ln.strip()
        i += 1
        if not s or s.startswith(';') or s.startswith('!') or s.startswith('source_filename') \
                or s.startswith('target ') or s.startswith('declare '):
            if s.startswith('declare '):
                m = re.search(r'@([\w.$]+)\(', s)
                if m:
                    mod.decls.add(m.group(1))
            continue
        if s.startswith('attributes #'):
            m = re.match(r'attributes #(\d+) = \{(.*)\}', s)
            mod.attr_groups[int(m.group(1))] = set(re.findall(r'[\w-]+', m.group(2)))
            continue
        if s.startswith('%') and ' = type ' in s:
            P = Parser(tokenize(s))
            name = P.next()[1]
            P.expect('=')
            P.expect('type')
            mod.types[name] = P.parse_type(mod)
            continue
        if s.startswith('@'):
            parse_global(mod, s)
            continue
        if s.startswith('define '):
            body = []
            while True:
                b = lines[i]
                i += 1
                if b.strip() == '}':
                    break
                body.append(b)
            parse_func(mod, s, body)
            continue
    for f in mod.funcs.values():
        f.naked = 'naked' in mod.attr_groups.get(f.attr_id, ())
    return mod


def parse_global(mod, s):
    s = re.sub(r',\s*!\w+\s*![\w.]+', '', s)
    P = Parser(tokenize(s))
    name = P.next()[1][1:].strip('"')
    P.expect('=')
    g = Global(name)
    # linkage / visibility words up to 'global' / 'constant'
    while True:
        k, v = P.peek()
        if v in ('global', 'constant'):
            g.const = (v == 'constant')
            P.p += 1
            break
        if v in ('internal', 'private'):
            g.internal = True
        if v in ('external',):
            g.external = True
        if k != 'word':
            raise IRError(f"bad global: {s}")
        P.p += 1
    if name.startswith('llvm.'):
        return
    g.ty = P.parse_type(mod)
    if P.peek()[0] is None or P.peek()[1] in (',',):
        g.init = None
    else:
        g.init = parse_const(mod, P, g.ty)
    while P.accept(','):
        k, v = P.next()
        if v == 'section':
            g.section = decode_cstr(P.next()[1]).decode()
        elif v == 'align':
            g.align = P.next()[1]
    mod.globals[name] = g


def parse_func(mod, header, body):
    toks = tokenize(header)
    P = Parser(toks)
    P.expect('define')
    while P.peek()[0] == 'word' and P.peek()[1] in ATTRS | {'internal', 'private', 'external', 'weak',
                                                              'linkonce', 'linkonce_odr', 'common'}:
        if P.peek()[1] in ('internal', 'private'):
            internal = True
        P.p += 1
        if P.peek()[1] == '(':
            P.skip_balanced()
    internal = any(t == ('word', 'internal') or t == ('word', 'private') for t in toks[:8])
    P.skip_attrs()
    rty = P.parse_type(mod)
    k, name = P.next()
    f = Func(name[1:].strip('"'))
    f.ret = rty
    f.internal = internal
    P.expect('(')
    if not P.accept(')'):
        while True:
            if P.peek()[1] == '...':
                P.p += 1
                P.expect(')')
                break
            pty = P.parse_type(mod)
            P.skip_attrs()
            pname = None
            if P.peek()[0] == 'loc':
                pname = P.next()[1]
            f.params.append((pname, pty))
            if P.accept(','):
                continue
            P.expect(')')
            break
    m = re.search(r'section "([^"]*)"', header)
    if m:
        f.section = m.group(1)
    ma = re.search(r'\s#(\d+)\s*\{?\s*$', header)
    f.attr_id = int(ma.group(1)) if ma else None
    # unnamed params get numbered names %0, %1 ...
    n = 0
    newp = []
    for pname, pty in f.params:
        if pname is None:
            pname = f'%{n}'
            n += 1
        newp.append((pname, pty))
    f.params = newp
    nums = [int(pn[1:]) for pn, _ in f.params if re.fullmatch(r'%\d+', pn)]
    n = max(nums) + 1 if nums else 0          # the unnamed entry block takes the next free number
    # body
    cur = None
    merged = []
    pending = None
    for b in body:
        if pending is not None:
            pending += ' ' + b.strip()
            if b.strip().startswith(']'):
                merged.append(pending)
                pending = None
            continue
        sb = b.strip()
        if re.match(r'^(%[-\w$.]+ = )?switch ', sb) and sb.endswith('['):
            pending = sb
            continue
        merged.append(b)
    for b in merged:
        s = b.strip()
        if not s or s.startswith(';'):
            continue
        s = re.sub(r'\s*;.*$', '', s) if '"' not in s else s
        s = re.sub(r',\s*!\w+\s*![\w.]+', '', s)
        s = re.sub(r',\s*!\w+\s*!\{[^}]*\}', '', s)
        m = re.match(r'^([-\w$.]+):', s)
        if m and not s.startswith('%'):
            cur = Block('%' + m.group(1))
            f.blocks.append(cur)
            continue
        if cur is None:
            cur = Block(f'%{n}')      # unnamed entry block takes the next free number
            f.blocks.append(cur)
        cur.insts.append(parse_inst(mod, s))
    mod.funcs[f.name] = f
    mod.order.append(f.name)
