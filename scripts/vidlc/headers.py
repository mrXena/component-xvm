"""Host callbacks and freestanding Guest bindings. SPDX-License-Identifier: Apache-2.0"""

from .cemit import GENERATED, HOST_INCLUDES, arguments, banner, ctype, section_banner, slash


def structure(name, fields, guest=False):
    tag = ("call_" if guest else "mr_xvm_") + name
    lines = [f"typedef struct {tag} {{"]
    for p in fields:
        kind = ctype(p.alias or p.type, guest)
        if p.indirect:
            qualifier = "const " if not p.writable else ""
            lines.append(f"    {qualifier}{kind} *{p.name};")
        else:
            suffix = f"[{p.count}]" if p.bound else ""
            lines.append(f"    {kind} {p.name}{suffix};")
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


def declaration_blocks(schema, scope, guest=False):
    prefix = "CALL_" if guest else "MR_XVM_"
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


def signature(fn, abi=None):
    guest = abi is not None
    args = [] if guest else ["MR_UNUSED struct mr_xvm *xvm"]
    lines = []
    for role, fields in fn.objects.items():
        name = f"{fn.name}_{role}"
        if lines:
            lines.append("")
        lines += structure(name, fields, guest)
        const = "const " if role == "param" and not fn.mutable else ""
        unused = "" if guest else "MR_UNUSED "
        args.append(f"{unused}{const}{ctype(name, guest)} *{role}")
    return lines, args or ["void"]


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
        add(f"call_{name}_t")
        add(f"mr_xvm_{name}_t")
    for name, (_, cases) in schema.enums.items():
        for case in cases:
            add(f"CALL_CASE_{name}_{case}")
    for fn in schema.functions:
        add(f"call_{fn.name}")
        add(f"mr_xvm_syscall_{fn.name}")
        for role in fn.objects:
            add(f"call_{fn.name}_{role}_t")
            add(f"mr_xvm_{fn.name}_{role}_t")


def common_header(schema, marshal_syscall_nr):
    check_symbols(schema)
    blocks = []
    for scope in ["", *schema.groups]:
        blocks += declaration_blocks(schema, scope)
    for fn in schema.functions:
        fields, args = signature(fn)
        block = [banner(f"{fn.group}/{fn.action}"),
                 macro_line(f"MR_XVM_ID_{fn.name}", f"({fn.nr}U)")]
        if fields:
            block += ["", *fields]
        block.append("")
        block.append(slash(f"#define MR_XVM_SYSCALL_{fn.name}()"))
        decl = arguments(f"    mr_err_t mr_xvm_syscall_{fn.name}", args, "", 79)
        block += [slash(line) for line in decl[:-1]]
        block.append(decl[-1])
        block.append(f"MR_XVM_SYSCALL_{fn.name}();")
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
        lines = [*HOST_INCLUDES, ""]
        first = True
        for fn in schema.functions:
            if fn.group == group:
                if not first:
                    lines.append("")
                first = False
                lines += [f"MR_XVM_SYSCALL({fn.group}, {fn.action}) {{",
                          "    return -MR_ENOSYS;", "}"]
        lines += ["#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */"]
        yield group, "\n".join(lines + [""])


def guest_files(schema, abi, marshal_syscall_nr):
    shared = join_blocks(declaration_blocks(schema, "", guest=True))
    for group in schema.groups:
        guard = f"__CALL_{group.upper()}_H__"
        header = [f"#ifndef {guard}", f"#define {guard}", "",
                  GENERATED, "",
                  "#include <stdint.h>", "",
                  "#ifdef __cplusplus", 'extern "C" {', "#endif /* __cplusplus */", "",
                  macro_line("CALL_MARSHAL_SYSCALL_NR",
                             f"({marshal_syscall_nr}U)")]
        if shared:
            header += ["", "#ifndef __VIDLC_SHARED_TYPES__",
                       "#define __VIDLC_SHARED_TYPES__", *shared,
                       "#endif /* __VIDLC_SHARED_TYPES__ */"]
        for block in declaration_blocks(schema, group, guest=True):
            header += ["", *block]
        source = [GENERATED, "",
                  f'#include "Call/{group}.h"',
                  '#include "Lib/syscall.h"']
        for fn in schema.functions:
            if fn.group != group:
                continue
            fields, args = signature(fn, abi)
            name = f"void call_{fn.name}"
            header += ["", banner(f"{fn.group}/{fn.action}"),
                       macro_line(f"CALL_ID_{fn.name}", f"({fn.nr}U)")]
            if fields:
                header += ["", *fields]
            header += ["", *arguments(name, args, ";")]
            source += ["", banner(f"{fn.group}/{fn.action}")]
            source += arguments(name, args, " {")
            source.append("    /* Call syscall */")
            word = "int" if abi.word == 4 else "intptr_t"
            slots = [f"({word})(uintptr_t){key}" if key in fn.objects else "0"
                     for key in ("param", "result")]
            source += arguments("    syscall3",
                                ["CALL_MARSHAL_SYSCALL_NR",
                                 f"CALL_ID_{fn.name}", *slots], ";")
            source.append("}")
        header += ["", "#ifdef __cplusplus", "}", "#endif /* __cplusplus */", "",
                   f"#endif /* {guard} */", ""]
        yield f"Call/{group}.h", "\n".join(header)
        yield f"Call/{group}.c", "\n".join(source + [""])
