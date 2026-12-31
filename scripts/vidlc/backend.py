"""Generate checked dual-object syscall handlers. SPDX-License-Identifier: Apache-2.0"""

from .cemit import GENERATED, HOST_INCLUDES, Writer, banner, ctype
from .codecs import array, convert, emit_codecs
from .helpers import helpers


MARSHAL_ARGS = ("mr_xvm_t *xvm", "mr_xvm_syscall_t *syscall", "void *priv")


def flag(value):
    return "MR_TRUE" if value else "MR_FALSE"


def factor(value):
    return f"{value}ULL" if isinstance(value, int) else f"param.{value}"


class Source(Writer):
    def __init__(self, program):
        super().__init__()
        self.program = program
        self.abi = program.abi

    def check(self, condition, error="-MR_EINVAL", cleanup=False):
        self.begin(f"if ({condition})")
        if cleanup:
            if error != "ret":
                self.emit(f"ret = {error};")
            self.emit("goto _exit;")
        else:
            self.emit(f"return {error};")
        self.end()

    def declarations(self, call):
        declarations = ["mr_err_t ret;"]
        if call.fn.params:
            declarations.append(f"mr_xvm_{call.fn.name}_param_t param;")
        if call.fn.results:
            result = "*result" if call.heap_result else "result"
            declarations.append(f"mr_xvm_{call.fn.name}_result_t {result};")
        if call.ranges:
            declarations.append(f"xvm_vidl_range_t ranges[{len(call.ranges)}];")
        if any(a.var.type != "bool" for a in call.heap):
            declarations.append("mr_size_t i;")
        for a in call.refs:
            if a.var.factors:
                declarations.append(f"mr_uint64_t {a.initial};")
            if a.var.actual:
                declarations.append(f"mr_uint64_t {a.output};")
            if a.stack:
                declarations.append(f"{ctype(a.var.type)} tmp{a.index};")
            elif not a.direct:
                declarations.append(f"{ctype(a.var.type)} *tmp{a.index} = MR_NULL;")
        for declaration in sorted(declarations, key=len, reverse=True):
            self.emit(declaration)

    def field(self, role, p):
        offset = self.abi.objects[self.fn.name, role].offsets[p.name]
        base = f"{self.ranges[role]}.data"
        return base if offset == 0 else f"{base} + {offset}U"

    def mapping(self, key, addr, size, write, string=False):
        args = ["xvm", "&" + self.ranges[key], addr, size]
        if string:
            self.call("xvm_vidl_map_string", args, result="ret")
        else:
            self.call("xvm_vidl_map", [*args, flag(write)], result="ret")
        self.check("ret != 0", "ret")

    def prepare(self, call):
        if self.fn.objects:
            self.emit("/* Check parameter */")
            for slot, role in enumerate(("param", "result"), start=1):
                if role in self.fn.objects:
                    self.check(f"!syscall->param[{slot}]")
            self.blank()
            self.emit("/* Map parameters */")
            for role in self.fn.objects:
                slot = 1 if role == "param" else 2
                layout = self.abi.objects[self.fn.name, role]
                self.mapping(role, f"*syscall->param[{slot}]", f"{layout.size}U",
                             slot == 2 or self.fn.mutable)
        for p in call.scalars:
            if p.direction != "out":
                convert(self, self.abi, p.type, f"param.{p.name}", self.field("param", p), True)
        for a in call.refs:
            p = a.var
            if p.factors:
                self.emit(f"{a.initial} = {factor(p.factors[0])};")
                for value in p.factors[1:]:
                    self.call("xvm_vidl_multiply", ["&" + a.initial, factor(value)], result="ret")
                    self.check("ret != 0", "ret")
                self.check(f"{a.initial} > {p.count}ULL", "-MR_ERANGE")
        for a in call.refs:
            p = a.var
            addr = f"xvm_vidl_load{8 * self.abi.word}({self.field('param', p)})"
            # ABI validation already bounds max_count * stride to the address width.
            stride = self.abi.layouts[p.type].size
            size = a.capacity if stride == 1 else f"{a.capacity} * {stride}U"
            self.mapping(f"buf{a.index}", addr, size, p.writable, p.type == "string")
        if call.check_overlap:
            self.check(f"xvm_vidl_overlap(ranges, {len(call.ranges)}U)")

    def buffers(self, call):
        if call.heap_result:
            self.call("mr_malloc", ["sizeof(*result)"], result="result")
            self.check("!result", "-MR_ENOMEM")
        for a in call.refs:
            p = a.var
            guest = self.ranges[f"buf{a.index}"] + ".data"
            if a.direct:
                value = "(const char *)" + guest if p.type == "string" else guest
            elif a.stack:
                tmp = f"tmp{a.index}"
                value = "&" + tmp
                if p.direction == "out":
                    self.call("mr_memset", [value, "0", f"sizeof({tmp})"])
                else:
                    convert(self, self.abi, p.type, tmp, guest, True)
            else:
                value = f"tmp{a.index}"
                if a.variable_capacity:
                    self.begin(f"if ({a.capacity} != 0)")
                self.call("xvm_vidl_alloc", [a.capacity, f"sizeof(*{value})"], result=value)
                self.check(f"!{value}", "-MR_ENOMEM", True)
                if p.direction == "out":
                    self.call("mr_memset", [value, "0", f"{a.capacity} * sizeof(*{value})"])
                else:
                    array(self, self.abi, p.type, value, guest, a.initial, True)
                    if a.initial != a.capacity:
                        self.begin(f"if ({a.initial} < {a.capacity})")
                        self.call("mr_memset", [f"{value} + {a.initial}", "0",
                                               f"({a.capacity} - {a.initial}) * sizeof(*{value})"])
                        self.end()
                if a.variable_capacity:
                    self.end()
            self.emit(f"param.{p.name} = {value};")

    def commit(self, call):
        for a in call.refs:
            if a.var.actual:
                r = next(r for r in self.fn.results if r.name == a.var.actual)
                value = call.result + r.name
                count = f"(mr_uint64_t){value}"
                if r.type.startswith("i"):
                    count = f"({value} > 0) ? {count} : 0"
                self.emit(f"{a.output} = {count};")
                self.check(f"{a.output} > {a.capacity}", "-MR_ERANGE", call.cleanup)
        for a in call.refs:
            if a.var.writable and not a.direct:
                guest = self.ranges[f"buf{a.index}"] + ".data"
                if a.stack:
                    convert(self, self.abi, a.var.type, f"tmp{a.index}", guest, False)
                else:
                    if a.variable_capacity or a.var.actual:
                        self.begin(f"if ({a.output} != 0)")
                    array(self, self.abi, a.var.type, f"tmp{a.index}", guest, a.output, False)
                    if a.variable_capacity or a.var.actual:
                        self.end()
        for p in call.scalars:
            if p.writable:
                convert(self, self.abi, p.type, f"param.{p.name}", self.field("param", p), False)
        for p in self.fn.results:
            convert(self, self.abi, p.type, call.result + p.name, self.field("result", p), False)
        self.emit("*syscall->ret = 0;")
        if call.cleanup:
            self.lines.append("_exit:")
            self.emit("/* Release buffers */")
            for a in reversed(call.heap):
                self.begin(f"if (tmp{a.index})")
                self.emit(f"mr_free(tmp{a.index});")
                self.end()
            if call.heap_result:
                self.emit("mr_free(result);")
            self.emit("return ret;")
        else:
            self.emit("return 0;")

    def handler(self, call):
        self.fn = call.fn
        self.ranges = {key: f"ranges[{i}]" for i, key in enumerate(call.ranges)}
        self.function_start(f"static mr_err_t xvm_vidl_marshal_{self.fn.name}",
                            MARSHAL_ARGS, blank=False)
        self.declarations(call)
        self.blank()
        self.prepare(call)
        if call.heap_result or call.refs:
            if self.fn.objects:
                self.blank()
            self.emit("/* Prepare buffers */")
            self.buffers(call)
        if self.fn.objects or call.heap_result or call.refs:
            self.blank()
        self.emit("/* Call user entry */")
        args = ["xvm"]
        if self.fn.params:
            args.append("&param")
        if self.fn.results:
            args.append("result" if call.heap_result else "&result")
        args.append("priv")
        self.call(f"mr_xvm_syscall_{self.fn.name}", args, result="ret")
        self.check("ret != 0", "ret", call.cleanup)
        if (self.fn.results or any(p.writable for p in call.scalars)
                or any(a.var.writable or a.var.actual for a in call.refs)):
            self.blank()
            self.emit("/* Write back */")
        self.commit(call)
        self.end()

    def render(self):
        name = self.abi.name
        self.lines = [GENERATED, "", *HOST_INCLUDES]
        if self.program.read.records or self.program.write.records:
            self.lines.append("#include <mrX/kernel/mr_service.h>")
        if self.program.heap:
            self.lines.append("#include <mrX/libc/mr_malloc.h>")
        self.lines += ["#include <mrX/libc/mr_string.h>", "",
                       "#if MR_CFG_XVM_SYSCALL_PARAM_NUM < 3",
                       '#error "XVM marshal requires three syscall parameter slots"',
                       "#endif /* MR_CFG_XVM_SYSCALL_PARAM_NUM < 3 */"]
        helper_lines = helpers(self.program)
        if helper_lines:
            self.lines += ["", banner("HELPERS"), *helper_lines]
        emit_codecs(self, self.program)
        for call in self.program.calls:
            self.lines += ["", banner(f"{call.fn.group}/{call.fn.action}")]
            self.handler(call)
        self.lines += ["", banner("MARSHAL")]
        self.function_start(f"mr_err_t mr_xvm_{name}_marshal", MARSHAL_ARGS, blank=False)
        if not self.program.calls:
            self.emit("(void)priv;")
        self.emit("/* Check parameter */")
        self.check("(!xvm) || (!syscall) || (!syscall->ret)")
        self.blank()
        self.emit("/* Check syscall number */")
        self.begin("if (syscall->nr != MR_XVM_MARSHAL_SYSCALL_NR)")
        self.emit("return -MR_ENOSYS;")
        self.end()
        self.blank()
        self.emit("/* Check action */")
        self.check("!syscall->param[0]")
        self.check("*syscall->param[0] > MR_UINT32_MAX", "-MR_ENOSYS")
        self.blank()
        self.emit("/* Dispatch action */")
        self.begin("switch ((mr_uint32_t)*syscall->param[0])")
        for fn in self.program.schema.functions:
            self.begin(f"case MR_XVM_ID_{fn.name}:")
            self.call(f"return xvm_vidl_marshal_{fn.name}", ["xvm", "syscall", "priv"])
            self.end()
        self.begin("default:")
        self.emit("return -MR_ENOSYS;")
        self.end()
        self.end()
        self.end()
        return "\n".join(self.lines + [
            "#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */", ""])
