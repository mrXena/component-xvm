"""Plan external buffers and reachable conversions. SPDX-License-Identifier: Apache-2.0"""

from dataclasses import dataclass

from .abi import Layout, align_up
from .frontend import SCALARS, Variable


RECORD_STACK_BYTES = 64


def host_layout(fields, layouts):
    """Budget for natural alignment of the Host fields."""
    size, align = 0, 1
    for p in fields:
        item = layouts[p.type]
        align = max(align, item.align)
        size = align_up(size, item.align) + p.count * item.size
    return Layout(align_up(size, align), align)


@dataclass
class Buffer:
    var: Variable
    index: int
    stack: bool = False

    @property
    def direct(self):
        return self.var.type in ("string", "u8")

    @property
    def initial(self):
        return f"count{self.index}" if self.var.factors else f"{self.var.count}ULL"

    @property
    def variable_capacity(self):
        grows = self.var.direction == "inout" and self.var.actual
        return bool(self.var.factors and not grows)

    @property
    def capacity(self):
        return self.initial if self.variable_capacity else f"{self.var.count}ULL"

    @property
    def output(self):
        return f"actual{self.index}" if self.var.actual else self.capacity


class Call:
    def __init__(self, fn, layouts):
        self.fn = fn
        self.scalars = [p for p in fn.params if not p.indirect]
        self.refs = [Buffer(p, i) for i, p in enumerate(fn.params) if p.indirect]
        budget = RECORD_STACK_BYTES
        self.heap_result = False
        if any(p.type not in SCALARS for p in fn.results):
            size = host_layout(fn.results, layouts).size
            self.heap_result = size > budget
            if not self.heap_result:
                budget -= size
        for a in self.refs:
            if not a.var.bound and layouts[a.var.type].size <= budget:
                a.stack = True
                budget -= layouts[a.var.type].size
        self.heap = [a for a in self.refs if not a.direct and not a.stack]
        self.cleanup = bool(self.heap or self.heap_result)
        self.result = "result->" if self.heap_result else "result."
        self.ranges = list(fn.objects) + [f"buf{a.index}" for a in self.refs]
        self.check_overlap = len(self.ranges) > 1 and (
            bool(fn.results) or any(p.writable for p in fn.params))


class Codecs:
    def __init__(self, schema, abi, kinds):
        for name in reversed(schema.structs):
            if name in kinds:
                kinds.update(p.type for p in schema.structs[name])
        self.records = [name for name in schema.structs if name in kinds]
        self.floats = kinds & {"f32", "f64"}
        self.widths = {8 * abi.layouts[k].size for k in kinds - schema.structs.keys()
                       if abi.layouts[k].size > 1}
        if 64 in self.widths:
            self.widths.add(32)


class Program:
    def __init__(self, schema, abi):
        self.schema = schema
        self.abi = abi
        layouts = {k: Layout(v.size, v.size) for k, v in abi.layouts.items()}
        for name, fields in schema.structs.items():
            layouts[name] = host_layout(fields, layouts)
        self.calls = [Call(fn, layouts) for fn in schema.functions]
        self.heap = any(call.cleanup for call in self.calls)
        read, write = set(), set()
        for call in self.calls:
            if call.refs:
                read.add(abi.address)
            for p in call.fn.params:
                if p.direction != "out":
                    read.add(p.type)
                if p.writable:
                    write.add(p.type)
            write.update(p.type for p in call.fn.results)
        self.read = Codecs(schema, abi, read)
        self.write = Codecs(schema, abi, write)
