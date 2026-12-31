"""Guest record and call object layouts. SPDX-License-Identifier: Apache-2.0"""

from dataclasses import dataclass
from pathlib import Path
import re
import tomllib

from .frontend import Schema


@dataclass
class Layout:
    size: int
    align: int
    offsets: dict[str, int] | None = None
    spans: tuple[tuple[int, int], ...] = ()

    @property
    def dense(self):
        return self.spans == ((0, self.size),)


def record_spans(fields, offsets, layouts):
    """Merge adjacent field bytes, never padding. Bound generated code size."""
    spans = []
    for p in fields:
        item = layouts[p.type]
        if item.offsets is None or item.dense:
            parts = [(0, item.size * p.count)]
        elif not item.spans or p.count > 4:
            return ()
        else:
            parts = [(i * item.size + start, size) for i in range(p.count)
                     for start, size in item.spans]
        for start, size in parts:
            start += offsets[p.name]
            if spans and sum(spans[-1]) == start:
                prev, length = spans.pop()
                spans.append((prev, length + size))
            else:
                spans.append((start, size))
            if len(spans) > 8:
                return ()
    return tuple(spans)


def align_up(size, alignment):
    return (size + alignment - 1) // alignment * alignment


class ABI:
    def __init__(self, path: Path, schema: Schema):
        data = tomllib.loads(path.read_text(encoding="utf-8-sig"))
        self.name = data.get("name")
        self.word = data.get("word_bytes")
        self.slots = data.get("param_slots")
        self.returns = data.get("return_slots")
        self.endian = data.get("endian")
        self.reserved = data.get("reserved_ids", [])
        alignment = data.get("alignment")
        if not (isinstance(self.name, str) and re.fullmatch("[a-z][a-z0-9_]*", self.name)
                and self.endian in ("little", "big")
                and type(self.word) is int and self.word in (4, 8)
                and type(self.slots) is int and 3 <= self.slots <= 64
                and type(self.returns) is int and 1 <= self.returns <= 8 // self.word
                and isinstance(self.reserved, list)
                and all(type(n) is int and 0 <= n <= 0xffffffff for n in self.reserved)
                and isinstance(alignment, dict)):
            raise ValueError(f"{path}: invalid ABI description")
        self.layouts = {"bool": Layout(1, 1), "string": Layout(1, 1)}
        for key in ("u8", "u16", "u32", "u64", "f32", "f64"):
            size = int(key[1:]) // 8
            align = alignment.get(key)
            if type(align) is not int or align not in (1, 2, 4, 8) or align > size:
                raise ValueError(f"{path}: invalid or missing alignment.{key}")
            self.layouts[key] = Layout(size, align)
            if key.startswith("u"):
                self.layouts["i" + key[1:]] = self.layouts[key]
        self.address = f"u{8 * self.word}"

        def layout(fields, loc):
            offsets = {}
            size, align = 0, 1
            for field in fields:
                item = self.layouts[self.address if field.indirect else field.type]
                align = max(align, item.align)
                offsets[field.name] = align_up(size, item.align)
                size = offsets[field.name] + (1 if field.indirect else field.count) * item.size
            size = align_up(size, align)
            if size >= 1 << (8 * self.word):
                raise ValueError(f"{loc}: object exceeds guest address space")
            return Layout(size, align, offsets)

        for name, fields in schema.structs.items():
            item = layout(fields, schema.locations[name])
            item.spans = record_spans(fields, item.offsets, self.layouts)
            self.layouts[name] = item
        self.objects = {}
        for fn in schema.functions:
            if fn.nr in self.reserved:
                raise ValueError(f"{fn.location}: {self.name} reserves action ID 0x{fn.nr:08X}")
            for p in fn.params:
                if p.count * self.layouts[p.type].size >= 1 << (8 * self.word):
                    raise ValueError(f"{fn.location}: {p.name} exceeds guest address space")
            for role, fields in fn.objects.items():
                self.objects[fn.name, role] = layout(fields, fn.location)
