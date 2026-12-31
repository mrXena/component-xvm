"""Parse VIDL and resolve scoped declarations. SPDX-License-Identifier: Apache-2.0"""

from dataclasses import dataclass, field
from pathlib import Path
import re

INTEGER = {f"{sign}{bits}": f"mr_{prefix}int{bits}_t"
           for sign, prefix in (("u", "u"), ("i", "")) for bits in (8, 16, 32, 64)}
SCALARS = {**INTEGER, "bool": "mr_uint8_t", "f32": "float", "f64": "double"}
RESERVED = set("""
alignas alignof and and_eq asm atomic_cancel atomic_commit atomic_noexcept auto
bitand bitor break case catch char char8_t char16_t char32_t class compl concept const
consteval constexpr constinit const_cast continue co_await co_return co_yield
decltype default delete do double dynamic_cast else enum explicit export extern
false float for friend goto if inline int long mutable namespace new noexcept not
not_eq nullptr operator or or_eq private protected public reflexpr register
reinterpret_cast requires restrict return short signed sizeof static static_assert
static_cast struct switch synchronized template this thread_local throw true try
typedef typeid typename typeof typeof_unqual union unsigned using virtual void volatile wchar_t while
xor xor_eq import string group record flags NULL
""".split()) | SCALARS.keys()
C_MACROS = {"errno": "<errno.h>", "stdin": "<stdio.h>", "stdout": "<stdio.h>",
            "stderr": "<stdio.h>"}
STDINT_MACRO = re.compile(
    r"(?:U?INT(?:[0-9]+|_(?:FAST|LEAST)[0-9]+|PTR|MAX)|PTRDIFF|SIZE|SIG_ATOMIC|WCHAR|WINT)"
    r"_(?:MIN|MAX|WIDTH)|U?INT(?:[0-9]+|MAX)_C")
NAME = re.compile(r"[A-Za-z_][A-Za-z_0-9]*")
NUMBER = re.compile(r"0[xX][0-9a-fA-F]+|[0-9]+")
TOKEN = re.compile(
    rf'(?P<skip>\s+|//[^\n]*|/\*.*?\*/)|{NAME.pattern}|{NUMBER.pattern}|'
    r'"[^"\r\n]*"|->|[{}@();,:*=\[\]-]|(?P<invalid>.)', re.DOTALL)
U64_MAX = (1 << 64) - 1


@dataclass(frozen=True)
class Loc:
    path: Path
    line: int
    col: int


def qualify(scope, name):
    return f"{scope}_{name}" if scope else name


def expand_tabs(text):
    result = []
    width = 0
    for char in text:
        if char == "\t":
            spaces = 4 - width % 4
            result.append(" " * spaces)
            width += spaces
        else:
            result.append(char)
            width += 1
    return "".join(result)


def source_line(path, line):
    try:
        lines = Path(path).read_text(encoding="utf-8-sig").splitlines()
    except OSError:
        return None
    return lines[line - 1] if 0 < line <= len(lines) else None


def excerpt(loc):
    line = source_line(str(loc.path), loc.line)
    if line is None:
        return []
    text = line.rstrip()
    caret = len(expand_tabs(line[:max(loc.col - 1, 0)]))
    return [f"    {expand_tabs(text)}", f"    {' ' * caret}^"]


class VidlError(ValueError):
    """A diagnostic with a primary location, notes and optional hints."""

    def __init__(self, message, loc=None, notes=()):
        self.message = message
        self.loc = loc
        self.notes = list(notes)
        super().__init__(self.render())

    def render(self):
        lines = []
        if self.loc:
            lines.append(f"{self.loc.path}:{self.loc.line}:{self.loc.col}: error: {self.message}")
            lines.extend(excerpt(self.loc))
        else:
            lines.append(f"error: {self.message}")
        for loc, text in self.notes:
            if loc:
                lines.append(f"{loc.path}:{loc.line}:{loc.col}: note: {text}")
                lines.extend(excerpt(loc))
            else:
                lines.append(f"hint: {text}")
        return "\n".join(lines)


def check_c_macro(name, loc):
    header = "<stdint.h>" if STDINT_MACRO.fullmatch(name) else C_MACROS.get(name)
    if header:
        raise VidlError(f"'{name}' conflicts with a C library macro", loc,
                        [(None, f"{header} may define '{name}'; choose another name")])


@dataclass
class Variable:
    name: str
    type: str
    direction: str = ""
    bound: str = ""
    factors: list[str | int] = field(default_factory=list)
    actual: str = ""
    count: int = 1
    alias: str = ""
    name_loc: Loc | None = None
    type_loc: Loc | None = None
    bound_loc: Loc | None = None
    actual_loc: Loc | None = None
    factor_locs: list[Loc] = field(default_factory=list)

    @property
    def indirect(self):
        return bool(self.direction and (self.bound or self.type not in SCALARS))

    @property
    def writable(self):
        return self.direction in ("out", "inout")


@dataclass
class Function:
    location: Loc
    group: str
    action: str
    nr: int
    params: list[Variable]
    results: list[Variable]
    id_loc: Loc | None = None

    @property
    def name(self):
        return qualify(self.group, self.action)

    @property
    def mutable(self):
        return any(p.writable and not p.indirect for p in self.params)

    @property
    def objects(self):
        return {key: fields for key, fields in (("param", self.params), ("result", self.results))
                if fields}


@dataclass
class Schema:
    constants: dict = field(default_factory=dict)
    enums: dict = field(default_factory=dict)
    structs: dict = field(default_factory=dict)
    functions: list[Function] = field(default_factory=list)
    groups: dict[str, int] = field(default_factory=dict)
    group_ids: dict[int, Loc] = field(default_factory=dict)
    prefixes: dict[str, str] = field(default_factory=dict)
    locations: dict[str, Loc] = field(default_factory=dict)
    scopes: dict[str, str] = field(default_factory=dict)
    files: set[Path] = field(default_factory=set)

    def guest_name(self, name):
        prefix = self.prefixes.get(name, self.prefixes.get(self.scopes[name], ""))
        return prefix + name

    def declare(self, scope, name, loc):
        key = qualify(scope, name)
        if key in self.locations:
            previous = self.locations[key]
            raise VidlError(f"duplicate declaration '{name}'", loc,
                            [(previous, f"'{name}' was previously declared here")])
        self.locations[key] = loc
        self.scopes[key] = scope
        return key

    def lookup(self, scope, token, loc):
        for owner in (scope, ""):
            key = qualify(owner, token)
            if self.scopes.get(key) == owner:
                return key
        raise VidlError(f"undefined name '{token}'", loc)

    def value(self, scope, token, loc):
        if NUMBER.fullmatch(token):
            return int(token, 16 if token.lower().startswith("0x") else 10)
        key = self.lookup(scope, token, loc)
        if key not in self.constants:
            raise VidlError(f"'{token}' is not a compile-time constant", loc,
                            [(None, "use an integer literal or a named constant")])
        return self.constants[key][1]


class Parser:
    def __init__(self, path, schema):
        self.path = path
        self.schema = schema
        self.tokens = TOKEN.finditer(path.read_text(encoding="utf-8-sig"))
        self.line = 1
        self.column = 1
        self.token = ""
        self.loc = Loc(path, 1, 1)
        self.advance()

    def advance(self):
        for match in self.tokens:
            text = match[0]
            if not match.lastgroup:
                self.token = text
                self.loc = Loc(self.path, self.line, self.column)
                self.column += len(text)
                return
            if match.lastgroup == "invalid":
                raise VidlError(f"invalid token {text!r}", Loc(self.path, self.line, self.column))
            if "\n" in text:
                self.line += text.count("\n")
                self.column = len(text) - text.rfind("\n")
            else:
                self.column += len(text)
        self.token = ""
        self.loc = Loc(self.path, self.line, self.column)

    def take(self, expected=None):
        token = self.token
        loc = self.loc
        if not token or (expected is not None and token != expected):
            raise VidlError(f"expected {expected or 'token'}, got {token or 'EOF'}", loc)
        self.advance()
        return token

    def accept(self, token):
        if self.token != token:
            return False
        self.advance()
        return True

    def name(self):
        loc = self.loc
        name = self.take()
        if not NAME.fullmatch(name) or name in RESERVED or name.startswith(("_", "mr_", "MR_")):
            raise VidlError(f"invalid or reserved name '{name}'", loc,
                            [(None, "names cannot start with '_', 'mr_' or 'MR_' or use a reserved keyword")])
        return name

    def field_name(self):
        loc = self.loc
        name = self.name()
        check_c_macro(name, loc)
        return name

    def integer(self, kind):
        loc = self.loc
        sign = -1 if self.accept("-") else 1
        value = sign * self.number(kind)
        bits = int(kind[1:])
        low = -(1 << (bits - 1)) if kind.startswith("i") else 0
        if not low <= value < low + (1 << bits):
            raise VidlError(f"{value} is outside {kind}", loc)
        return value

    def number(self, kind=None):
        loc = self.loc
        token = self.take()
        if not NUMBER.fullmatch(token):
            raise VidlError(f"expected integer, got '{token}'", loc)
        value = int(token, 16 if token.lower().startswith("0x") else 10)
        if kind and value >= 1 << int(kind[1:]):
            bits = int(kind[1:])
            raise VidlError(f"{value} is outside {kind}", loc,
                            [(None, f"valid range is 0..{(1 << bits) - 1}")])
        return value

    def product(self):
        factors, locations = [], []
        while True:
            loc = self.loc
            if self.accept("("):
                inner, inner_locs = self.product()
                self.take(")")
                factors.extend(inner)
                locations.extend(inner_locs)
            elif NUMBER.fullmatch(self.token):
                factors.append(self.take())
                locations.append(loc)
            elif NAME.fullmatch(self.token):
                factors.append(self.name())
                locations.append(loc)
            else:
                raise VidlError(f"expected length factor, got '{self.token or 'EOF'}'", loc)
            if not self.accept("*"):
                return factors, locations

    def variable(self, role):
        name_loc = self.loc
        name = self.field_name()
        p = Variable(name, "", name_loc=name_loc)
        if role == "param" and self.accept("@"):
            direction_loc = self.loc
            p.direction = self.take()
            if p.direction not in ("in", "out", "inout"):
                raise VidlError(f"unknown direction '@{p.direction}'", direction_loc,
                                [(None, "use @in, @out or @inout")])
            if self.accept("("):
                start = self.loc
                first, first_locs = self.product()
                if p.direction == "out" and self.token == ")":
                    if len(first) != 1 or not NAME.fullmatch(str(first[0])):
                        raise VidlError("expected an integer result name", start,
                                        [(None, "use @out(name) or @out(capacity -> name)")])
                    p.actual = first.pop()
                    p.actual_loc = first_locs[0]
                else:
                    p.factors = first
                    p.factor_locs = first_locs
                    if p.direction != "in" and self.accept("->"):
                        p.actual_loc = self.loc
                        p.actual = self.name()
                self.take(")")
        self.take(":")
        p.type_loc = self.loc
        p.type = self.take()
        if role != "result" and self.accept("["):
            p.bound_loc = self.loc
            if NUMBER.fullmatch(self.token):
                p.bound = self.take()
            elif NAME.fullmatch(self.token):
                p.bound = self.name()
            else:
                raise VidlError(f"expected array capacity, got '{self.token or 'EOF'}'", self.loc,
                                [(None, "use a positive integer or a named constant")])
            self.take("]")
        return p

    def annotations(self, kind):
        """An absent profix inherits the group prefix; an empty one clears it."""
        locations = {}
        prefix = None
        while self.token == "@":
            loc = self.loc
            self.take("@")
            key = self.take()
            if key not in ("id", "profix"):
                raise VidlError(f"unknown {kind} annotation '@{key}'", loc,
                                [(None, "use @id(number) or @profix(name)")])
            if key in locations:
                raise VidlError(f"duplicate @{key}", loc,
                                [(locations[key], f"@{key} was previously declared here")])
            locations[key] = loc
            self.take("(")
            if key == "id":
                nr = self.integer("u16")
            else:
                value_loc = self.loc
                prefix = "" if self.token == ")" else self.take()
                if prefix.startswith('"'):
                    prefix = prefix[1:-1]
                if prefix and (not NAME.fullmatch(prefix) or prefix.startswith("_")):
                    raise VidlError("invalid @profix", value_loc,
                                    [(None, "use a C identifier starting with a letter")])
                if prefix and not prefix.endswith("_"):
                    prefix += "_"
            self.take(")")
        if "id" not in locations:
            raise VidlError(f"missing {kind} ID", self.loc, [(None, "add @id(number)")])
        return nr, locations["id"], prefix

    def action(self, scope):
        action_id, loc, prefix = self.annotations("action")
        nr = (self.schema.groups[scope] << 16) | action_id
        action_loc = self.loc
        action = self.name()
        key = self.schema.declare(scope, action, action_loc)
        if prefix is not None:
            self.schema.prefixes[key] = prefix
        self.take("(")
        params = []
        if self.token != ")":
            params.append(self.variable("param"))
            while self.accept(","):
                params.append(self.variable("param"))
        self.take(")")
        self.take("->")
        results = []
        if self.accept("("):
            results.append(self.variable("result"))
            self.take(",")
            results.append(self.variable("result"))
            while self.accept(","):
                results.append(self.variable("result"))
            self.take(")")
        elif not self.accept("void"):
            results.append(self.variable("result"))
        self.take(";")
        self.schema.functions.append(Function(action_loc, scope, action, nr, params, results, loc))

    def declaration(self, scope):
        loc = self.loc
        if scope and self.token == "@":
            return self.action(scope)
        keyword = self.take()
        if keyword not in ("record", "enum", "flags", "const"):
            hint = None
            if keyword == "service":
                hint = "use '@id(number) group <name> { ... }' instead of 'service'"
            elif keyword == "define":
                hint = "declare constants as 'const NAME: u32 = value;'"
            elif keyword == "@" or keyword not in ("{", "}"):
                hint = "declare actions as '@id(number) name(...) -> result;'"
            raise VidlError(f"expected declaration, got '{keyword}'", loc,
                            [(None, hint)] if hint else ())
        name_loc = self.loc
        name = self.name()
        key = self.schema.declare(scope, name, name_loc)
        if keyword == "const":
            self.take(":")
            kind_loc = self.loc
            kind = self.take()
            if kind not in INTEGER:
                raise VidlError(f"constant '{name}' requires an integer type", kind_loc,
                                [(None, "supported types: i8/u8, i16/u16, i32/u32, i64/u64")])
            self.take("=")
            self.schema.constants[key] = (kind, self.integer(kind))
            self.take(";")
            return
        self.take("{")
        if keyword == "record":
            fields = []
            while self.token != "}":
                fields.append(self.variable("field"))
                self.take(";")
            self.schema.structs[key] = fields
        else:
            flags = keyword == "flags"
            kind = "u32" if flags else "i32"
            cases = {}
            case_locs = {}
            value = int(flags)
            while True:
                case_loc = self.loc
                case = self.name()
                if self.accept("="):
                    value = self.integer(kind)
                if case in cases:
                    raise VidlError(f"duplicate case '{case}'", case_loc,
                                    [(case_locs[case], f"'{case}' was previously declared here")])
                limit = 1 << (32 if flags else 31)
                if value >= limit:
                    raise VidlError(f"case '{case}' does not fit in {kind}", case_loc,
                                    [(None, f"assign an explicit value below {limit}")])
                cases[case] = value
                case_locs[case] = case_loc
                value = 1 << value.bit_length() if flags else value + 1
                if not self.accept(",") or self.token == "}":
                    break
            self.schema.enums[key] = (kind, cases)
        self.take("}")

    def file(self, active):
        while self.token:
            loc = self.loc
            if self.accept("import"):
                path = self.take()
                if not path.startswith('"') or len(path) <= 2:
                    raise VidlError("expected a quoted import path", loc)
                self.take(";")
                load(self.path.parent / path[1:-1], self.schema, active, loc)
            elif self.token == "group":
                raise VidlError("missing group ID", loc,
                                [(None, "declare groups as '@id(number) group name { ... }'")])
            elif self.token == "@":
                group_id, loc, prefix = self.annotations("group")
                self.take("group")
                if group_id in self.schema.group_ids:
                    raise VidlError(f"duplicate group ID {group_id}", loc,
                                    [(self.schema.group_ids[group_id],
                                      f"group ID {group_id} was previously declared here")])
                name_loc = self.loc
                scope = self.name()
                self.schema.declare("", scope, name_loc)
                for old in self.schema.groups:
                    if old.lower() == scope.lower():
                        raise VidlError(f"duplicate group filename '{scope}'", name_loc,
                                        [(self.schema.locations[old],
                                          f"group '{old}' produces the same filename")])
                self.schema.groups[scope] = group_id
                self.schema.group_ids[group_id] = loc
                if prefix:
                    self.schema.prefixes[scope] = prefix
                self.take("{")
                while not self.accept("}"):
                    self.declaration(scope)
            else:
                self.declaration("")


def resolve_fields(schema, fields, scope, loc, params=False, runtime_names=()):
    seen = {}
    noun = "parameter" if params else "field"
    for p in fields:
        if p.name in seen:
            raise VidlError(f"duplicate {noun} '{p.name}'", p.name_loc or loc,
                            [(seen[p.name].name_loc, f"'{p.name}' was previously declared here")])
        seen[p.name] = p
        if p.type == "string":
            if not p.bound:
                raise VidlError("string requires a fixed bound", p.type_loc or loc,
                                [(None, "use string[N], where N includes the terminating NUL")])
            if p.direction != "in":
                raise VidlError("string only supports @in", p.name_loc or loc)
            if p.actual or p.factors:
                raise VidlError("string does not take a length binding", p.name_loc or loc,
                                [(None, "use @in: string[N]; the first NUL determines the length")])
        elif p.type not in SCALARS:
            try:
                key = schema.lookup(scope, p.type, p.type_loc or loc)
            except VidlError:
                raise VidlError(f"unknown type '{p.type}'", p.type_loc or loc,
                                [(None, "declare the type at top level or in the same group")]) from None
            if key in schema.enums:
                p.alias, p.type = key, schema.enums[key][0]
            elif key in schema.structs:
                p.type = key
            else:
                raise VidlError(f"'{p.type}' is not a type", p.type_loc or loc)
        if p.bound:
            bound_loc = p.bound_loc or loc
            if p.bound in runtime_names:
                raise VidlError("array capacity must be a compile-time constant", bound_loc,
                                [(None, f"'{p.bound}' is a runtime parameter; "
                                        "use a positive integer or a named constant")])
            if not NUMBER.fullmatch(p.bound):
                try:
                    key = schema.lookup(scope, p.bound, bound_loc)
                except VidlError:
                    raise VidlError("array capacity must be a compile-time constant", bound_loc,
                                    [(None, f"'{p.bound}' is not a named constant")]) from None
                if key not in schema.constants:
                    raise VidlError("array capacity must be a compile-time constant", bound_loc,
                                    [(None, f"'{p.bound}' is not a named constant")])
                p.count = schema.constants[key][1]
            else:
                p.count = schema.value(scope, p.bound, bound_loc)
            if not 0 < p.count <= U64_MAX:
                raise VidlError(f"array capacity must be positive, got {p.count}", bound_loc)
        elif p.factors or p.actual:
            raise VidlError("length binding requires an array", p.name_loc or loc)
        if params and not p.direction:
            if p.bound or p.type in schema.structs:
                raise VidlError(f"missing direction for parameter '{p.name}'", p.name_loc or loc,
                                [(None, "add @in, @out or @inout after the parameter name")])
            p.direction = "in"


def lengths(schema, fn):
    params = {p.name: p for p in fn.params}
    results = {p.name: p for p in fn.results}
    for p in fn.params:
        if p.actual:
            loc = p.actual_loc or p.name_loc or fn.location
            r = results.get(p.actual)
            if r is None:
                raise VidlError(f"output length '{p.actual}' does not name a result", loc,
                                [(None, "declare it after '->' as an integer result")])
            if r.alias or r.type not in INTEGER:
                raise VidlError(f"output length '{p.actual}' must name an integer result", loc,
                                [(None, f"result '{p.actual}' has type {r.type}")])
        product = 1
        dynamic = False
        for i, token in enumerate(p.factors):
            loc = p.factor_locs[i] if i < len(p.factor_locs) else p.name_loc or fn.location
            if token in params:
                n = params[token]
                if n.alias or n.direction != "in" or n.indirect or n.type not in INTEGER:
                    hint = "length expressions only accept unsigned input scalar parameters"
                    if n.direction != "in":
                        hint = f"parameter '{token}' is declared @{n.direction}"
                    elif n.indirect:
                        hint = f"parameter '{token}' is an array or record, not a scalar"
                    elif n.type in INTEGER:
                        hint = f"parameter '{token}' has type {n.type}"
                    raise VidlError(f"length input '{token}' must be an unsigned integer input", loc,
                                    [(None, hint)])
                if not n.type.startswith("u"):
                    raise VidlError(f"length input '{token}' must be an unsigned integer input", loc,
                                    [(None, f"parameter '{token}' has signed type {n.type}; use u32 or similar")])
                dynamic = True
            else:
                try:
                    value = schema.value(fn.group, token, loc)
                except VidlError as exc:
                    if exc.loc and exc.message.startswith("undefined name"):
                        raise VidlError(exc.message, loc,
                                        [(None, "length expressions may refer to unsigned input "
                                                "parameters or named constants")]) from None
                    raise
                if not 0 <= value <= U64_MAX or (not dynamic and product * value > U64_MAX):
                    raise VidlError("length expression exceeds the supported range", loc)
                p.factors[i] = value
                if not dynamic:
                    product *= value
        if p.factors and not dynamic:
            if product > p.count:
                raise VidlError(f"length expression {product} exceeds array capacity {p.count}",
                                p.factor_locs[0] if p.factor_locs else p.name_loc or fn.location,
                                [(p.bound_loc, f"capacity '{p.bound}' is {p.count}")])
            p.factors = [product]


def load(path, schema, active, loc=None):
    path = path.resolve()
    if path in active:
        raise VidlError("import cycle detected", loc or Loc(path, 1, 1),
                        [(None, f"cannot import '{path}' recursively")])
    if path not in schema.files:
        Parser(path, schema).file(active | {path})
        schema.files.add(path)


def parse(path: Path):
    schema = Schema()
    load(path, schema, set())
    ordered = {}

    def visit(name, active):
        if name in ordered:
            return
        loc = schema.locations[name]
        fields = schema.structs[name]
        if not fields:
            raise VidlError(f"record '{name}' cannot be empty", loc)
        if name in active:
            raise VidlError(f"record '{name}' is recursive", loc,
                            [(None, "records may contain records, but must not contain themselves")])
        resolve_fields(schema, fields, schema.scopes[name], loc)
        for p in fields:
            if p.type in schema.structs:
                visit(p.type, active | {name})
        ordered[name] = fields

    for name in schema.structs:
        visit(name, set())
    schema.structs = ordered
    ids = {}
    for fn in schema.functions:
        if fn.nr in ids:
            previous = ids[fn.nr]
            action_id = fn.nr & 0xffff
            raise VidlError(f"duplicate action ID {action_id} in group '{fn.group}'", fn.id_loc,
                            [(previous.id_loc, f"ID {action_id} is already used by '{previous.name}'")])
        ids[fn.nr] = fn
        names = {p.name for p in fn.params}
        resolve_fields(schema, fn.params, fn.group, fn.location, True, names)
        resolve_fields(schema, fn.results, fn.group, fn.location)
        lengths(schema, fn)
    return schema
