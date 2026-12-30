"""Scalar and nested record conversions. SPDX-License-Identifier: Apache-2.0"""

from .abi import ABI
from .analysis import Program
from .cemit import LINE_WIDTH, Writer, banner, ctype
from .frontend import SCALARS


def unpack(kind, bits):
    if kind in ("f32", "f64"):
        return f"xvm_vidl_decode_{kind}({bits})"
    return f"({ctype(kind)}){bits}"


def pack(kind, value):
    if kind in ("f32", "f64"):
        return f"xvm_vidl_encode_{kind}({value})"
    return f"(mr_uint64_t){value}"


def integer_codec(width, little, decode):
    """Use byte accesses even for unaligned fields. Wide operations reuse u32."""
    native = f"mr_uint{width}_t"
    if decode:
        lines = [f"MR_INLINE {native} xvm_vidl_load{width}(const mr_uint8_t *data) {{"]
    else:
        lines = [f"MR_INLINE void xvm_vidl_store{width}(mr_uint8_t *data, {native} bits) {{"]
    if width == 64:
        low, high = ("data", "data + 4") if little else ("data + 4", "data")
        if decode:
            lines.append(f"    return xvm_vidl_load32({low})")
            lines.append(f"         | ((mr_uint64_t)xvm_vidl_load32({high}) << 32);")
        else:
            lines.append(f"    xvm_vidl_store32({low}, (mr_uint32_t)bits);")
            lines.append(f"    xvm_vidl_store32({high}, (mr_uint32_t)(bits >> 32));")
    else:
        for i in range(width // 8):
            index = i if little else width // 8 - 1 - i
            if decode:
                term = f"(({native})data[{index}] << {8 * i})" if i else f"data[{index}]"
                if not i:
                    lines.append("    return " + term)
                elif len(lines[-1]) + len(term) + 4 <= LINE_WIDTH:
                    lines[-1] += " | " + term
                else:
                    lines.append("         | " + term)
            else:
                term = f"(bits >> {8 * i})" if i else "bits"
                lines.append(f"    data[{index}] = (mr_uint8_t){term};")
        if decode:
            lines[-1] += ";"
    return "\n".join(lines + ["}"])


def float_helpers(kind, decode, encode):
    native = ctype(kind)
    bits = ctype("u" + kind[1:])
    text = f"typedef char xvm_vidl_check_{kind}[sizeof({native}) == sizeof({bits}) ? 1 : -1];"
    if decode:
        text += f"""

MR_INLINE {native} xvm_vidl_decode_{kind}({bits} bits) {{
    {native} value;
    mr_memcpy(&value, &bits, sizeof(value));
    return value;
}}"""
    if encode:
        text += f"""

MR_INLINE {bits} xvm_vidl_encode_{kind}({native} value) {{
    {bits} bits;
    mr_memcpy(&bits, &value, sizeof(bits));
    return bits;
}}"""
    return text


def convert(out: Writer, abi: ABI, kind, host, guest, decode):
    """Convert a single lvalue, whether a field, array element or scalar."""
    layout = abi.layouts[kind]
    if layout.offsets is not None:
        op = "decode" if decode else "encode"
        out.call(f"xvm_vidl_{op}_{kind}", [f"&{host}", guest])
    elif layout.size == 1:
        byte = f"*({guest})" if " " in guest else "*" + guest
        dst, src = (host, byte) if decode else (byte, host)
        if kind == "i8":
            src = f"(mr_int8_t){src}" if decode else f"(mr_uint8_t){src}"
        out.emit(f"{dst} = {src};")
    elif decode:
        value = f"xvm_vidl_load{layout.size * 8}({guest})"
        if not kind.startswith("u"):
            value = unpack(kind, value)
        out.emit(f"{host} = {value};")
    else:
        value = pack(kind, host) if kind.startswith("f") else host
        out.call(f"xvm_vidl_store{layout.size * 8}", [guest, value])


def bulk_copy(kind):
    return kind in SCALARS and kind not in ("bool", "u8")


def array(out: Writer, abi: ABI, kind, host, guest, count, decode, *, fixed_field=False):
    """Use the same Guest stride and conversions for fields and parameters."""
    dst, src = (host, guest) if decode else (guest, host)
    if kind in ("u8", "bool"):
        out.call("mr_memcpy", [dst, src, count if fixed_field else f"(mr_size_t){count}"])
        return
    layout = abi.layouts[kind]
    width = layout.size
    numeric = bulk_copy(kind)
    if numeric:
        out.if_call("xvm_vidl_native", [guest, host, f"sizeof(*{host})", f"{width}U", count])
    elif layout.dense:
        out.emit(f"if (xvm_vidl_layout_{kind}()")
        out.begin(f"    && xvm_vidl_aligned({guest}, {host}))")
    if numeric or layout.dense:
        out.call("mr_memcpy", [dst, src, f"(mr_size_t){count} * {width}U"])
        out.otherwise()
    out.begin(f"for (i = 0; i < {count}; i++)")
    address = f"{guest} + i * {width}U"
    convert(out, abi, kind, host + "[i]", address, decode)
    out.end()
    if numeric or layout.dense:
        out.end()


def layout_check(program, name):
    """Check each nested layout once in the generated expression tree."""
    layout = program.abi.layouts[name]
    native = ctype(name)
    first = 1 if program.abi.endian == "little" else 0
    terms = [f"(*(const mr_uint8_t *)&one == {first})", f"(sizeof({native}) == {layout.size}U)"]
    checked = set()
    for p in program.schema.structs[name]:
        terms.append(f"(MR_OFFSET_OF({native}, {p.name}) == {layout.offsets[p.name]}U)")
        if p.type not in checked:
            checked.add(p.type)
            if p.type in program.schema.structs:
                terms.append(f"xvm_vidl_layout_{p.type}()")
            else:
                terms.append(f"(sizeof({ctype(p.type)}) == {program.abi.layouts[p.type].size}U)")
    first_line = " && ".join(terms[:2])
    if len("    return ") + len(first_line) <= LINE_WIDTH:
        terms[:2] = [first_line]
    condition = "\n        && ".join(terms)
    return f"""MR_INLINE mr_bool_t xvm_vidl_layout_{name}(void) {{
    const mr_uint16_t one = 1;
    return {condition};
}}"""


def copy_fields(out, name, spans, decode):
    out.begin(f"if (xvm_vidl_layout_{name}())")
    for start, size in spans:
        offset = f" + {start}U" if start else ""
        host = "host"
        if start:
            host = ("(mr_uint8_t *)host" if decode else "(const mr_uint8_t *)host") + offset
        guest = "guest" + offset
        dst, src = (host, guest) if decode else (guest, host)
        out.call("mr_memcpy", [dst, src, f"{size}U"])
    out.emit("return;")
    out.end()


def record(out: Writer, program: Program, name, decode):
    host = ("" if decode else "const ") + ctype(name)
    guest = ("const " if decode else "") + "mr_uint8_t"
    op = "decode" if decode else "encode"
    out.function_start(f"MR_INLINE void xvm_vidl_{op}_{name}",
                       [f"{host} *host", f"{guest} *guest"], blank=False)
    fields = program.schema.structs[name]
    layouts = program.abi.layouts
    if any(p.bound and p.type not in ("bool", "u8") for p in fields):
        out.emit("mr_size_t i;")
    if layouts[name].spans:
        copy_fields(out, name, layouts[name].spans, decode)
    for p in fields:
        offset = layouts[name].offsets[p.name]
        address = f"guest + {offset}U" if offset else "guest"
        target = f"host->{p.name}"
        if p.bound:
            array(out, program.abi, p.type, target, address, f"{p.count}U", decode,
                  fixed_field=True)
        else:
            convert(out, program.abi, p.type, target, address, decode)
    out.end()


def emit_codecs(out: Writer, program: Program):
    read, write = program.read, program.write
    blocks = []
    decoders, encoders = set(read.records), set(write.records)
    records = decoders | encoders
    arrays = {a.var.type for call in program.calls for a in call.heap}
    arrays.update(p.type for name in records for p in program.schema.structs[name] if p.bound)
    numeric = any(bulk_copy(kind) for kind in arrays)
    if numeric or any(program.abi.layouts[kind].dense for kind in arrays):
        blocks.append("""MR_INLINE mr_bool_t xvm_vidl_aligned(const void *guest, const void *host) {
    const mr_uintptr_t align = sizeof(mr_uintptr_t) - 1U;
    return (((mr_uintptr_t)guest ^ (mr_uintptr_t)host) & align) == 0;
}""")
    if numeric:
        first = 1 if program.abi.endian == "little" else 0
        blocks.append(f"""MR_INLINE mr_bool_t xvm_vidl_native(const void *guest, const void *host,
                                    mr_size_t stride, mr_size_t width,
                                    mr_uint64_t count) {{
    const mr_uint16_t one = 1;
    return (stride == width) && (count >= 32U / width)
        && xvm_vidl_aligned(guest, host)
        && ((width == 1) || (*(const mr_uint8_t *)&one == {first}));
}}""")
    little = program.abi.endian == "little"
    for width in sorted(read.widths | write.widths):
        if width in read.widths:
            blocks.append(integer_codec(width, little, True))
        if width in write.widths:
            blocks.append(integer_codec(width, little, False))
    for kind in sorted(read.floats | write.floats):
        blocks.append(float_helpers(kind, kind in read.floats, kind in write.floats))
    # Schema order places nested records before their users.
    for name in program.schema.structs:
        if name not in records:
            continue
        if program.abi.layouts[name].spans:
            blocks.append(layout_check(program, name))
        for names, decode in ((decoders, True), (encoders, False)):
            if name not in names:
                continue
            block = Writer()
            record(block, program, name, decode)
            blocks.append("\n".join(block.lines))
    if not blocks:
        return
    out.lines += ["", banner("CODEC")]
    for index, block in enumerate(blocks):
        if index:
            out.lines.append("")
        out.lines.extend(block.splitlines())
