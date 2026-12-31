"""Host callbacks and freestanding Guest bindings. SPDX-License-Identifier: Apache-2.0"""

import re
from textwrap import wrap

from .analysis import Buffer
from .cemit import (GENERATED, HOST_INCLUDES, LINE_WIDTH, arguments,
                    banner, ctype, section_banner, slash)
from .frontend import RESERVED, VidlError, check_c_macro


STDINT_TYPE = re.compile(r"u?int(?:[0-9]+|_(?:fast|least)[0-9]+|ptr|max)_t")
GUEST_RESERVED = RESERVED | set("""
    size_t ptrdiff_t max_align_t wint_t mbstate_t sig_atomic_t time_t clock_t
    fpos_t va_list tm timespec syscall_exit
""".split())


def member(p, guest=None):
    kind = ctype(p.alias or p.type, guest)
    if p.indirect:
        qualifier = "const " if not p.writable else ""
        return f"{qualifier}{kind} *{p.name};"
    suffix = f"[{p.count}]" if p.bound else ""
    return f"{kind} {p.name}{suffix};"


def structure(name, fields, guest=None):
    tag = guest.guest_name(name) if guest else "mr_xvm_" + name
    lines = [f"typedef struct {tag} {{"]
    lines.extend("    " + member(p, guest) for p in fields)
    lines.append(f"}} {tag}_t;")
    return lines


def literal(value, kind):
    if value == -(1 << 63):
        return "(-9223372036854775807LL - 1)"
    if kind.startswith("u"):
        suffix = "ULL" if kind == "u64" else "U"
    else:
        suffix = "LL" if kind == "i64" else ""
    return f"({value}{suffix})"


MACRO_VALUE_COLUMN = 41


def macro_line(name, value):
    prefix = f"#define {name}"
    pad = max(1, MACRO_VALUE_COLUMN - 1 - len(prefix))
    return f"{prefix}{' ' * pad}{value}"


def macro_lines(entries):
    return [macro_line(name, value) for name, value in entries]


def type_alias(kind, name):
    prefix = f"typedef {kind}"
    pad = max(1, MACRO_VALUE_COLUMN - 1 - len(prefix))
    return f"{prefix}{' ' * pad}{name};"


def join_blocks(blocks):
    lines = []
    for block in blocks:
        if not block:
            continue
        if lines:
            lines.append("")
        lines.extend(block)
    return lines


def declaration_blocks(schema, scope, guest=None):
    prefix = schema.prefixes.get(scope, "").upper() if guest else "MR_XVM_"
    blocks = []
    constants = []
    for name, (kind, value) in schema.constants.items():
        if schema.scopes[name] == scope:
            constants.append((f"{prefix}CONST_{name}", literal(value, kind)))
    if constants:
        blocks.append([section_banner("const"), *macro_lines(constants)])
    for name, (kind, cases) in schema.enums.items():
        if schema.scopes[name] == scope:
            entries = [(f"{prefix}CASE_{name}_{case}", literal(value, kind))
                       for case, value in cases.items()]
            blocks.append([section_banner("enum", name),
                           type_alias(ctype(kind, guest), ctype(name, guest)),
                           *macro_lines(entries)])
    for name, fields in schema.structs.items():
        if schema.scopes[name] == scope:
            blocks.append([section_banner("struct", name),
                           *structure(name, fields, guest)])
    return blocks


def host_signature(fn):
    args = ["MR_UNUSED struct mr_xvm *xvm"]
    lines = []
    for role, fields in fn.objects.items():
        name = f"{fn.name}_{role}"
        if lines:
            lines.append("")
        lines += structure(name, fields)
        const = "const " if role == "param" and not fn.mutable else ""
        args.append(f"MR_UNUSED {const}{ctype(name)} *{role}")
    args.append("MR_UNUSED void *priv")
    return lines, args


def doc_line(label, text):
    """Align continuation lines with the description, preserving identifiers."""
    start = f" * {label} "
    return wrap(text, width=LINE_WIDTH, initial_indent=start,
                subsequent_indent=" * " + " " * (len(label) + 1),
                break_long_words=False, break_on_hyphens=False)


def function_docs(fn, inputs=None, outputs=None):
    """Use the public parameter names on each side of the binding."""
    host = inputs is None
    verb = "Handle" if host else "Invoke"
    lines = ["/**", f" * @brief {verb} {fn.group}.{fn.action}."]
    notes = []
    lengths, written_counts = {}, {}
    for p in fn.params:
        name = p.name if host else inputs[p.name]
        if len(p.factors) == 1 and isinstance(p.factors[0], str):
            role = "Initial length" if p.direction == "inout" and p.actual else "Capacity"
            lengths.setdefault(p.factors[0], []).append(f"{role} of `{name}` in elements.")
        if p.actual:
            written_counts.setdefault(p.actual, []).append(f"`{name}`")

    def result_description(p):
        if p.name not in written_counts:
            return f"`{p.alias or p.type}` value." if host else f"Result `{p.name}`."
        targets = " and ".join(written_counts[p.name])
        return f"Number of valid elements in {targets}." + (
            " Nonpositive values indicate no valid elements." if p.type.startswith("i") else "")

    if host or fn.params or fn.results:
        lines.append(" *")
    if host:
        lines.append(" * @param[in] xvm Calling virtual machine.")
        if fn.params:
            mode = "in,out" if fn.mutable else "in"
            lines.append(f" * @param[{mode}] param Call arguments.")
    for i, p in enumerate(fn.params):
        name = p.name if host else inputs[p.name]
        direction = "in,out" if p.direction == "inout" else p.direction
        label = f"  - {name} [{direction}]" if host else f"@param[{direction}] {name}"
        kind = p.alias or p.type
        details = []
        buffer = Buffer(p, i)
        if p.type == "string":
            description = "NUL-terminated string."
            details.append(f"Capacity: {p.count} bytes including NUL.")
        elif p.bound:
            description = f"Buffer of `{kind}` elements."
            factors = [inputs.get(f, f) if not host else f for f in p.factors]
            length = " * ".join(map(str, factors)) or str(p.count)
            if buffer.variable_capacity:
                details.append(f"Capacity: {length} elements (max {p.count}).")
            else:
                details.append(f"Capacity: {p.count} elements.")
            if buffer.initial != buffer.capacity:
                details.append(f"Initial length: {length} elements.")
            if p.writable:
                written = length
                if p.actual:
                    written = f"result->{p.actual}" if host else outputs[p.actual]
                details.append(f"Written: {written}.")
        elif p.name in lengths:
            description = " ".join(lengths[p.name])
        else:
            description = f"`{kind}` value."
        lines += doc_line(label, description)
        indent = "    " if host else " " * (len(label) + 1)
        for detail in details:
            lines += doc_line(indent + "-", detail)
        if p.indirect and buffer.direct:
            note = f"`{name}` uses Guest memory directly."
            if p.writable:
                note += " Writes cannot be rolled back."
            notes += doc_line("@note", note)
    if host:
        if fn.results:
            lines.append(" * @param[out] result Business results.")
            for p in fn.results:
                lines += doc_line(f"  - {p.name}:", result_description(p))
        lines.append(" * @param[in] priv The syscall private data.")
        lines.append(" * @return 0 on success, a negative dispatch error on failure.")
    elif len(fn.results) == 1:
        lines += doc_line("@return", result_description(fn.results[0]))
    else:
        for p in fn.results:
            lines += doc_line(f"@param[out] {outputs[p.name]}", result_description(p))
    if notes:
        lines += [" *", *notes]
    lines.append(" */")
    return lines


def check_symbols(schema):
    # These public XVM typedefs share the mr_xvm_<name>_t namespace.
    reserved = """
        status return none syscall except_nr except event datamem binary
        debug debug_probe debug_breaktable mmio mmio_ops mmio_region
        gdb gdb_state gdb_parse_state gdb_parse gdb_reply gdb_ops
        isa isa_reg_type isa_regdesc isa_target isa_ops isa_marshal
    """
    symbols = {f"mr_xvm_{name}_t" for name in reserved.split()}

    def add(name):
        if name in symbols:
            raise ValueError(f"duplicate C symbol {name}")
        symbols.add(name)

    for name in (*schema.structs, *schema.enums):
        add(f"mr_xvm_{name}_t")
    for name, (_, cases) in schema.enums.items():
        for case in cases:
            add(f"MR_XVM_CASE_{name}_{case}")
    for fn in schema.functions:
        add(f"mr_xvm_syscall_{fn.name}")
        for role in fn.objects:
            add(f"mr_xvm_{fn.name}_{role}_t")

    check_guest_symbols(schema)


def check_guest_symbols(schema):
    """Check final C names after group qualification and prefix overrides."""
    declared = {}
    macros = {"CALL_MARSHAL_SYSCALL_NR": None}
    for fn in schema.functions:
        macros[f"CALL_ID_{fn.name}"] = fn.location

    def check_macro(symbol, loc):
        if symbol in macros:
            origin = macros[symbol]
            notes = [(origin, "macro generated here")] if origin else []
            raise VidlError(f"'{symbol}' conflicts with a generated Guest macro", loc, notes)

    def guest_symbol(symbol, key, *, macro=False):
        loc = schema.locations[key]
        check_c_macro(symbol, loc)
        if symbol in GUEST_RESERVED or STDINT_TYPE.fullmatch(symbol):
            raise VidlError(f"reserved Guest C symbol '{symbol}'", loc)
        check_macro(symbol, loc)
        if symbol in declared:
            raise VidlError(f"duplicate Guest C symbol '{symbol}'", loc,
                            [(declared[symbol], "previous declaration is here")])
        declared[symbol] = loc
        if macro:
            macros[symbol] = loc

    for name in (*schema.structs, *schema.enums):
        guest_symbol(ctype(name, schema), name)
    for name in schema.structs:
        guest_symbol(schema.guest_name(name), name)
    for name, (_, cases) in schema.enums.items():
        prefix = schema.prefixes.get(schema.scopes[name], "").upper()
        for case in cases:
            guest_symbol(f"{prefix}CASE_{name}_{case}", name, macro=True)
    for name in schema.constants:
        prefix = schema.prefixes.get(schema.scopes[name], "").upper()
        guest_symbol(f"{prefix}CONST_{name}", name, macro=True)
    # Members have their own C scopes, but the preprocessor expands them too.
    for fields in schema.structs.values():
        for p in fields:
            check_macro(p.name, p.name_loc)
    for fn in schema.functions:
        guest_symbol(schema.guest_name(fn.name), fn.name)
        for p in (*fn.params, *fn.results):
            check_macro(p.name, p.name_loc)


def common_header(schema, marshal_syscall_nr):
    check_symbols(schema)
    blocks = []
    for scope in ["", *schema.groups]:
        blocks += declaration_blocks(schema, scope)
    for fn in schema.functions:
        fields, args = host_signature(fn)
        block = [banner(f"{fn.group}/{fn.action}"),
                 macro_line(f"MR_XVM_ID_{fn.name}", f"(0x{fn.nr:08X}U)")]
        if fields:
            block += ["", *fields]
        block.append("")
        block.append(slash(f"#define MR_XVM_SYSCALL_{fn.name}()"))
        decl = arguments(f"    mr_err_t mr_xvm_syscall_{fn.name}", args, "", 79)
        block += [slash(line) for line in decl[:-1]]
        block.append(decl[-1])
        block += ["", *function_docs(fn), f"MR_XVM_SYSCALL_{fn.name}();"]
        blocks.append(block)
    lines = ["#ifndef __MR_XVMGEN_H__", "#define __MR_XVMGEN_H__", "",
             GENERATED, "",
             "#include <mrX/mr_config.h>",
             "#if defined(MR_USE_COMPONENT_XVM_MARSHAL)",
             "#include <mrX/libc/mr_compiler.h>",
             "#include <mrX/libc/mr_errno.h>",
             "#include <mrX/libc/mr_types.h>",
             "#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */", "",
             "#ifdef __cplusplus", 'extern "C" {', "#endif /* __cplusplus */", "",
             "#if defined(MR_USE_COMPONENT_XVM_MARSHAL)",
             "struct mr_xvm;", "",
             macro_line("MR_XVM_MARSHAL_SYSCALL_NR", f"({marshal_syscall_nr}U)")]
    body = join_blocks(blocks)
    if body:
        lines += ["", *body]
    lines += ["#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */", "",
              "#ifdef __cplusplus", "}", "#endif /* __cplusplus */", "",
              "#endif /* __MR_XVMGEN_H__ */", ""]
    return "\n".join(lines)


def stub_files(schema):
    for group in schema.groups:
        lines = [GENERATED, "", *HOST_INCLUDES, ""]
        first = True
        for fn in schema.functions:
            if fn.group == group:
                if not first:
                    lines.append("")
                first = False
                lines += [*function_docs(fn), f"MR_XVM_SYSCALL({fn.group}, {fn.action}) {{",
                          "    return -MR_ENOSYS;", "}"]
        lines += ["#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */"]
        yield group, "\n".join(lines + [""])


def guest_function(fn, abi, schema):
    """Expose business values only. The two ECALL objects live on the Guest stack."""
    args, initializers, writeback = [], [], []
    inputs, outputs = {}, {}
    used = {ctype(p.alias or p.type, schema) for p in (*fn.params, *fn.results)}

    def argument(p, name, pointer=False):
        # A parameter may shadow the syscall helper or a typedef used later.
        if name == "syscall3" or name.endswith("_t") or name.startswith("CALL_"):
            name = "arg_" + name
        while name in used:
            name += "_"
        used.add(name)
        kind = ctype(p.alias or p.type, schema)
        if p.indirect and not p.writable:
            kind = "const " + kind
        star = "*" if pointer or p.indirect else ""
        args.append(f"{kind} {star}{name}")
        return name

    for p in fn.params:
        inline_output = p.writable and not p.indirect
        name = argument(p, p.name, inline_output)
        inputs[p.name] = name
        if inline_output:
            writeback.append(f"    *{name} = mr_param.{p.name};")
            name = "0" if p.direction == "out" else "*" + name
        initializers.append(f"        .{p.name} = {name},")

    result_type = "void"
    if len(fn.results) == 1:
        result = fn.results[0]
        result_type = ctype(result.alias or result.type, schema)
        outputs[result.name] = "return value"
        writeback.append("    return mr_result;")
    else:
        for p in fn.results:
            name = argument(p, "out_" + p.name, True)
            outputs[p.name] = name
            writeback.append(f"    *{name} = mr_result.{p.name};")

    name = f"{result_type} {schema.guest_name(fn.name)}"
    args = args or ["void"]
    declaration = function_docs(fn, inputs, outputs) + arguments(name, args, ";")
    body = arguments(name, args, " {")
    if fn.params:
        body += ["    struct {", *("        " + member(p, schema) for p in fn.params),
                 "    } mr_param = {", *initializers, "    };"]
    if len(fn.results) == 1:
        # A single field has offset zero and the same size/alignment as its type.
        body.append(f"    {result_type} mr_result = {{0}};")
    elif fn.results:
        body += ["    struct {", *("        " + member(p, schema) for p in fn.results),
                 "    } mr_result = {0};"]
    if fn.objects:
        body.append("")
    body.append("    /* Call syscall */")
    word = "int" if abi.word == 4 else "intptr_t"
    slots = [f"({word})(uintptr_t)&mr_{key}" if key in fn.objects else "0"
             for key in ("param", "result")]
    body += arguments("    syscall3", ["CALL_MARSHAL_SYSCALL_NR",
                                     f"CALL_ID_{fn.name}", *slots], ";")
    body += [*writeback, "}"]
    return declaration, body


def guest_files(schema, abi, marshal_syscall_nr):
    shared = join_blocks(declaration_blocks(schema, "", guest=schema))
    for group in schema.groups:
        guard = f"__CALL_{group.upper()}_H__"
        header = [f"#ifndef {guard}", f"#define {guard}", "",
                  GENERATED, "",
                  "#include <stdint.h>", "",
                  "#ifdef __cplusplus", 'extern "C" {', "#endif /* __cplusplus */"]
        if shared:
            header += ["", "#ifndef __VIDLC_SHARED_TYPES__",
                       "#define __VIDLC_SHARED_TYPES__", *shared,
                       "#endif /* __VIDLC_SHARED_TYPES__ */"]
        for block in declaration_blocks(schema, group, guest=schema):
            header += ["", *block]
        source = [GENERATED, "",
                  f'#include "Call/{group}.h"',
                  '#include "Lib/syscall.h"', "",
                  macro_line("CALL_MARSHAL_SYSCALL_NR", f"({marshal_syscall_nr}U)")]
        for fn in schema.functions:
            if fn.group != group:
                continue
            declaration, body = guest_function(fn, abi, schema)
            title = banner(f"{fn.group}/{fn.action}")
            header += ["", title, *declaration]
            source += ["", title, macro_line(f"CALL_ID_{fn.name}", f"(0x{fn.nr:08X}U)"),
                       "", *body]
        header += ["", "#ifdef __cplusplus", "}", "#endif /* __cplusplus */", "",
                   f"#endif /* {guard} */", ""]
        yield f"Call/{group}.h", "\n".join(header)
        yield f"Call/{group}.c", "\n".join(source + [""])
