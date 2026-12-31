"""VIDL front end, ABI and binding generation. SPDX-License-Identifier: Apache-2.0"""

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(SCRIPTS))
from vidlc import compile_vidl
from vidlc.abi import ABI
from vidlc.analysis import Program
from vidlc.frontend import parse


class CompilerTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.source = self.root / "main.vidl"
        self.rv32 = SCRIPTS / "vidlc/riscv32.toml"

    def compile(self, text):
        self.source.write_text(text, encoding="utf-8")
        return compile_vidl(self.source)

    def test_imports_and_layout(self):
        shared = self.root / "shared.vidl"
        shared.write_text("record outer { items: item[N]; } const N: u8 = 2;"
                          "record item { tag: u8; value: f64; }", encoding="utf-8-sig")
        files = self.compile('import "shared.vidl"; import "shared.vidl";'
                             "@id(1) group a { @id(0x20) f(x@in: outer, n: u64) -> y: outer; }"
                             "@id(2) group b { @id(3) f() -> x: item; }")
        schema = parse(self.source)
        abi = ABI(self.rv32, schema)
        self.assertEqual(list(schema.structs), ["item", "outer"])
        self.assertEqual(abi.layouts["outer"].size, 32)
        self.assertEqual(abi.objects["a_f", "param"].offsets, {"x": 0, "n": 8})
        self.assertEqual(abi.objects["a_f", "result"].size, 32)
        self.assertIn("typedef struct item", files["Call/b.h"])
        self.assertIn("typedef struct item", files["Call/a.h"])
        self.assertNotIn("Call/_shared.h", files)
        self.assertNotIn("VIDLC_STATIC_ASSERT", files["Call/a.h"])
        self.assertIn("const mr_xvm_outer_t *x;", files["mr_xvmgen.h"])
        self.assertNotIn("mr_malloc", files["xvmgen_riscv32.c"])
        shared.write_text('import "main.vidl";', encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "cycle"):
            parse(self.source)

    def test_group_ids(self):
        other = self.root / "other.vidl"
        other.write_text("@id(0) group a { @id(65535) f() -> void; }")
        files = self.compile('import "other.vidl"; @id(0xFFFF) group b {'
                             '@id(65535) f() -> void; @id(0) g() -> void; }')
        for name, value in (("a_f", "0000FFFF"), ("b_f", "FFFFFFFF"), ("b_g", "FFFF0000")):
            self.assertRegex(files["mr_xvmgen.h"], rf"MR_XVM_ID_{name}\s+\(0x{value}U\)")
            self.assertRegex(files[f"Call/{name[0]}.c"], rf"CALL_ID_{name}\s+\(0x{value}U\)")
        with self.assertRaisesRegex(ValueError, "duplicate group ID 0") as caught:
            self.compile('import "other.vidl"; @id(0) group b {}')
        self.assertIn("other.vidl:1:1: note:", str(caught.exception))
        with self.assertRaisesRegex(ValueError, "missing group ID"):
            self.compile("group a {}")
        with self.assertRaisesRegex(ValueError, "reserves action ID 0x00000000"):
            self.compile("@id(0) group s { @id(0) ping() -> void; }")
        for value in ("65536", "-1"):
            with self.assertRaisesRegex(ValueError, "outside u16"):
                self.compile(f"@id({value}) group a {{}}")
            with self.assertRaisesRegex(ValueError, "outside u16"):
                self.compile(f"@id(1) group a {{ @id({value}) f() -> void; }}")

    def test_slots(self):
        files = self.compile("@id(1) group s { @id(1) ping() -> void; @id(2) get() -> v: u64;"
                             "@id(3) set(x@inout: i8) -> void; }")
        guest = files["Call/s.c"]
        self.assertIn(
            "    syscall3(CALL_MARSHAL_SYSCALL_NR, CALL_ID_s_ping, 0, 0);",
            guest)
        self.assertIn("CALL_ID_s_get, 0,", guest)
        self.assertIn("(int)(uintptr_t)&mr_result);", guest)
        self.assertIn("CALL_ID_s_set,", guest)
        self.assertIn("(int)(uintptr_t)&mr_param, 0);", " ".join(guest.split()))
        self.assertIn("void s_set(int8_t *x)", guest)
        self.assertIn(".x = *x,", guest)
        self.assertIn("*x = mr_param.x;", guest)
        self.assertIn("uint64_t s_get(void);", files["Call/s.h"])
        self.assertIn("return mr_result;", guest)
        self.assertNotIn("syscall2(", guest)
        self.assertNotIn("MR_XVM_MARSHAL_SYSCALL_NR", guest)
        self.assertRegex(guest,
                         r"#define CALL_MARSHAL_SYSCALL_NR\s+\(1U\)")
        self.assertNotIn("MR_XVM_MARSHAL_SYSCALL_NR", files["Call/s.h"])
        custom = compile_vidl(self.source, marshal_syscall_nr=7)
        self.assertRegex(custom["Call/s.c"],
                         r"#define CALL_MARSHAL_SYSCALL_NR\s+\(7U\)")
        self.assertIn("syscall3(CALL_MARSHAL_SYSCALL_NR,", custom["Call/s.c"])
        self.assertIn("#define MR_XVM_MARSHAL_SYSCALL_NR       (7U)",
                      custom["mr_xvmgen.h"])
        for invalid in (0, -1, 0x80000000):
            with self.subTest(nr=invalid), self.assertRaisesRegex(
                    ValueError, "marshal syscall number"):
                compile_vidl(self.source, marshal_syscall_nr=invalid)
        backend = files["xvmgen_riscv32.c"]
        self.assertIn("/* Write back */", backend)
        self.assertIn("if (!syscall->param[1]) {", backend)
        self.assertIn("if (!syscall->param[2]) {", backend)
        self.assertIn("if (syscall->nr != MR_XVM_MARSHAL_SYSCALL_NR) {",
                      backend)
        self.assertIn("switch ((mr_uint32_t)*syscall->param[0]) {", backend)
        host = files["mr_xvmgen.h"]
        self.assertIn("MR_XVM_SYSCALL_s_ping();", host)
        self.assertNotIn("MR_XVM_SYSCALL(_group, _action)", host)
        self.assertIn("#if defined(MR_USE_COMPONENT_XVM_MARSHAL)\n"
                      "struct mr_xvm;\n\n"
                      "#define MR_XVM_MARSHAL_SYSCALL_NR       (1U)\n", host)
        self.assertEqual(host.count("MR_XVM_MARSHAL_SYSCALL_NR"), 1)
        header = (SCRIPTS.parent / "include/mr_xvm.h").read_text(encoding="utf-8")
        self.assertIn("#define MR_XVM_SYSCALL(_group, _action)", header)
        self.assertIn(" * @brief This macro function defines an XVM syscall.",
                      header)
        self.assertNotIn("MR_XVM_MARSHAL_SYSCALL_NR", header)

    def test_guest_values(self):
        files = self.compile("@id(7) group gpio {"
                             "@id(1) write(pin: u32, high: bool) -> status: i32;"
                             "@id(2) get(out_pin: u32, syscall3: u32) -> (pin: u32, high: bool); }")
        header = files["Call/gpio.h"]
        self.assertIn("int32_t gpio_write(uint32_t pin, uint8_t high);", header)
        self.assertNotIn("call_gpio_", header)
        self.assertNotIn("typedef", header)
        self.assertNotIn("_param_t", header)
        self.assertNotIn("_result_t", header)
        self.assertIn("void gpio_get(uint32_t out_pin, uint32_t arg_syscall3, "
                      "uint32_t *out_pin_, uint8_t *out_high);", " ".join(header.split()))
        self.assertIn("*out_pin_ = mr_result.pin;", files["Call/gpio.c"])
        self.assertIn("*out_high = mr_result.high;", files["Call/gpio.c"])
        self.assertIn("@param[out] out_pin_ Result `pin`.", header)

    def test_profix(self):
        source = ('record shared { id: u32; } '
                  '@profix("board_") @id(1) group gpio {'
                  'enum mode { low, high } const N: u8 = 4; '
                  'record config { level: mode; data: shared; } '
                  '@id(1) write(level: mode) -> value: mode; '
                  '@id(2) @profix(fast) read(cfg@in: config) -> value: shared; '
                  '@profix() @id(3) reset() -> void; }')
        files = self.compile(source)
        header = files["Call/gpio.h"]
        self.assertIn("board_gpio_mode_t board_gpio_write(board_gpio_mode_t level);", header)
        self.assertIn("board_gpio_mode_t level;", header)
        self.assertIn("shared_t data;", header)
        self.assertIn("BOARD_CASE_gpio_mode_high", header)
        self.assertIn("BOARD_CONST_gpio_N", header)
        for output in (header, files["Call/gpio.c"]):
            self.assertIn("shared_t fast_gpio_read(const board_gpio_config_t *cfg)", output)
            self.assertIn("void gpio_reset(void)", output)
        plain = self.compile(source.replace('@profix("board_")', "").replace("@profix(fast)", ""))
        for path in ("mr_xvmgen.h", "xvmgen_riscv32.c"):
            self.assertEqual(files[path], plain[path])

    def test_profix_errors(self):
        for text, message in (
            ('@id(1) @profix("bad name") group s {}', "invalid @profix"),
            ('@id(1) group s { @id(1) @profix(3) f() -> void; }', "invalid @profix"),
            ('@id(1) @profix(one) @profix(two) group s {}', "duplicate @profix"),
            ('@id(1) group s { @profix(a) @profix() @id(2) f() -> void; }', "duplicate @profix"),
            ('@profix(api) group s {}', "missing group ID"),
            ('@id(1) group s { @profix(api) f() -> void; }', "missing action ID"),
            ('@id(1) @profix(a) group b { @id(1) f() -> void; }'
             '@id(2) group a_b { @id(1) f() -> void; }', "duplicate Guest C symbol 'a_b_f'"),
            ('record size { id: u32; }', "reserved Guest C symbol 'size_t'"),
        ):
            with self.subTest(text=text), self.assertRaisesRegex(ValueError, message):
                self.compile(text)

    def test_host_priv(self):
        files = self.compile("@id(1) group s { @id(1) ping() -> void; "
                             "@id(2) put(priv: u32) -> void; "
                             "@id(3) get() -> priv: u32; "
                             "@id(4) add(x: u32) -> sum: u32; }")
        host = files["mr_xvmgen.h"]
        self.assertEqual(host.count("MR_UNUSED void *priv)"), 4)
        self.assertEqual(host.count("@param[in] priv The syscall private data."), 4)
        backend = " ".join(files["xvmgen_riscv32.c"].split())
        for name, args in (("ping", ""), ("put", "&param, "), ("get", "&result, "),
                           ("add", "&param, &result, ")):
            self.assertIn(f"mr_xvm_syscall_s_{name}(xvm, {args}priv);", backend)
        self.assertIn("void s_put(uint32_t priv);", files["Call/s.h"])
        self.assertNotIn("void *priv", files["Call/s.h"])

    def test_handler_declarations(self):
        files = self.compile("@id(1) group file { @id(1) read(buf@out(n -> size): u8[64], "
                             "n: u32, state@out: i32) -> size: u32; }")
        self.assertIn("uint32_t file_read(uint8_t *buf, uint32_t n, int32_t *state);",
                      files["Call/file.h"])
        self.assertIn(".state = 0,", files["Call/file.c"])
        self.assertIn("*state = mr_param.state;", files["Call/file.c"])
        self.assertIn("Capacity: n elements (max 64).", files["mr_xvmgen.h"])
        self.assertIn("Written: result->size.", files["mr_xvmgen.h"])
        self.assertIn("@param[out] buf", files["Call/file.h"])
        self.assertIn("@param[in] n Capacity of `buf` in elements.", files["Call/file.h"])
        self.assertIn("@return Number of valid elements in `buf`.", files["Call/file.h"])
        self.assertIn("Written: return value.", files["Call/file.h"])
        self.assertIn("@note `buf` uses Guest memory directly.", files["mr_xvmgen.h"])
        backend = files["xvmgen_riscv32.c"]
        self.assertIn("    mr_xvm_file_read_result_t result;\n"
                      "    mr_xvm_file_read_param_t param;\n"
                      "    xvm_vidl_range_t ranges[3];\n"
                      "    mr_uint64_t actual0;\n"
                      "    mr_uint64_t count0;\n"
                      "    mr_err_t ret;", backend)
        self.assertNotIn("param.state =", backend)
        self.assertIn("if (bytes == 0) {\n"
                      "        range->data = MR_NULL;\n"
                      "        range->bytes = 0;\n"
                      "        range->write = MR_FALSE;", backend)

    def test_scopes(self):
        files = self.compile("const N: u32 = 3; @id(1) group a { const N: u32 = 4;"
                             "record item { data: u8[N]; } enum e { x = -2, y } }"
                             "@id(2) group b { record item { data: u8[N]; } flags f { x, y, z } }")
        self.assertIn("data[4]", files["Call/a.h"])
        self.assertIn("data[3]", files["Call/b.h"])
        self.assertNotIn("a_item_t", files["Call/b.h"])
        self.assertRegex(files["Call/b.h"],
                         r"#define CASE_b_f_x\s+\(1U\)\n"
                         r"#define CASE_b_f_y\s+\(2U\)\n"
                         r"#define CASE_b_f_z\s+\(4U\)")
        for line in files["Call/b.h"].splitlines():
            if line.startswith("typedef uint32_t"):
                self.assertEqual(line.rfind("b_f_t"), 40)
        self.assertRegex(files["mr_xvmgen.h"],
                         r"#define MR_XVM_CASE_a_e_y\s+\(-1\)")

    def test_buffer_plans(self):
        self.compile("@id(1) group s { @id(1) f(a@in(n): u8[8], b@out(n): u16[8],"
                     "c@out(n -> n): u16[8], d@inout(n): i32[8],"
                     "e@inout(n -> n): u32[8], n: u32) -> n: i64; }")
        schema = parse(self.source)
        call = Program(schema, ABI(self.rv32, schema)).calls[0]
        self.assertEqual([a.capacity for a in call.refs],
                         ["count0", "8ULL", "count2", "count3", "8ULL"])
        self.assertEqual(call.refs[3].output, "count3")
        self.assertEqual(call.refs[4].initial, "count4")
        self.assertEqual(call.refs[4].output, "actual4")
        self.assertEqual(len(call.heap), 4)

    def test_record_stack_budget(self):
        source = self.compile("record row { bits: bool[32]; }"
                              "record big { rows: row[3]; } @id(1) group s {"
                              "@id(1) f(a@inout: row, b@out: row) -> v: row;"
                              "@id(2) g() -> v: big; }")["xvmgen_riscv32.c"]
        self.assertIn("mr_xvm_row_t tmp0;", source)
        self.assertIn("mr_xvm_row_t *tmp1 = MR_NULL;", source)
        self.assertIn("xvm_vidl_encode_row(&tmp0,", source)
        self.assertIn("mr_xvm_s_f_result_t result;", source)
        self.assertIn("result = mr_malloc(sizeof(*result));", source)
        self.assertNotIn("xvm_vidl_native", source)

    def test_record_copy(self):
        files = self.compile("record item { valid: bool; delta: i16; value: f32; }"
                             "record row { time: u64; items: item[2]; }"
                             "record pair { a: u32; b: u32; }"
                             "record block { pairs: pair[2]; }"
                             "record large { items: item[1000000]; }"
                             "@id(1) group s { @id(1) f(a@inout: row[8], b@inout: block[8],"
                             "flag: bool) -> ok: bool; }")
        schema = parse(self.source)
        layouts = ABI(self.rv32, schema).layouts
        self.assertEqual(layouts["row"].spans, ((0, 9), (10, 7), (18, 6)))
        self.assertEqual(layouts["large"].spans, ())
        self.assertTrue(layouts["block"].dense)
        for field in ("valid", "flag", "ok"):
            self.assertIn(f"mr_uint8_t {field};", files["mr_xvmgen.h"])
        self.assertIn("uint8_t valid;", files["Call/s.h"])
        self.assertIn("uint8_t flag", files["Call/s.h"])
        self.assertIn("uint8_t s_f(", files["Call/s.h"])
        source = files["xvmgen_riscv32.c"]
        self.assertIn("#include <mrX/kernel/mr_service.h>", source)
        self.assertNotIn("#include <stddef.h>", source)
        self.assertIn("MR_OFFSET_OF(mr_xvm_item_t, delta) == 2U", source)
        self.assertIn("host->valid = *guest;", source)
        self.assertIn("*guest = host->valid;", source)
        self.assertIn("typedef char xvm_vidl_check_f32[sizeof(float)", source)
        self.assertIn("return xvm_vidl_load32(data)\n         | ((mr_uint64_t)", source)
        self.assertLess(source.index("xvm_vidl_encode_item("), source.index("xvm_vidl_layout_row("))
        self.assertLess(source.index("xvm_vidl_store16("), source.index("xvm_vidl_load32("))
        for body in source.split("static mr_err_t xvm_vidl_marshal_")[0].split(" {\n")[1:]:
            body = body.split("\n}")[0]
            self.assertNotIn("/*", body)
            self.assertNotIn("\n\n", body)
        self.assertIn("&& xvm_vidl_layout_item()", source)
        self.assertIn("mr_memcpy(tmp1, ranges[3].data,", source)
        self.assertNotIn("mr_memcpy(tmp0, ranges[2].data,", source)
        self.assertIn("mr_memcpy(guest + 10U,", source)
        self.assertNotIn("XVM_VIDL_COPY", source)
        self.assertNotIn("__builtin_memcpy", source)
        self.assertIn("xvm_vidl_decode_f32(xvm_vidl_load32(guest + 4U))", source)

    def test_buffer_initialization(self):
        source = self.compile("@id(1) group s { @id(1) f(a@in(n): u32[32], "
                              "b@inout(n): f32[32], c@inout(n -> m): u16[32], "
                              "d@out: u32[8], n: u32) -> m: u32; }")["xvmgen_riscv32.c"]
        self.assertNotIn("mr_memset(data", source)
        self.assertNotIn("mr_memset(tmp0", source)
        self.assertNotIn("mr_memset(tmp1", source)
        self.assertIn("mr_memset(tmp2 + count2", source)
        self.assertIn("mr_memset(tmp3, 0,", source)
        self.assertIn("mr_memcpy(tmp0, ranges[2].data,", source)
        self.assertIn("mr_memcpy(ranges[4].data, tmp2, (mr_size_t)actual2 * 2U)", source)
        self.assertIn("xvm_vidl_load32(ranges[2].data + i * 4U)", source)

    def test_forward_lengths(self):
        files = self.compile("const N: u32 = 2; @id(1) group s { @id(1)"
                             "f(a@out(w * (h * N) -> size): u8[32], w: u64, h: u32,"
                             "b@inout(0): u8[2], c@in: string[4]) -> size: i32; }")
        source = files["xvmgen_riscv32.c"]
        self.assertIn("xvm_vidl_multiply(&count0, param.h)", source)
        self.assertIn("xvm_vidl_multiply(&count0, 2ULL)", source)
        self.assertIn("(result.size > 0) ?", source)
        self.assertIn("mr_memchr(base, '\\0', (mr_size_t)limit)", source)
        self.assertIn("xvm_vidl_map_string(xvm,", source)
        self.assertIn("xvm_vidl_overlap(ranges,", source)
        self.assertNotIn("\x00", source)
        self.assertNotIn("mr_malloc", source)
        source = self.compile("@id(1) group s { @id(1) f(a@in: u8[4]) -> void; }")["xvmgen_riscv32.c"]
        self.assertNotIn("xvm_vidl_map_string", source)
        self.assertNotIn("xvm_vidl_overlap", source)
        self.assertNotIn("mr_bool_t string", source)

    def test_errors(self):
        for text in (
            "define N 8", "struct s { i32 a; };", "@id(1) ping() -> void;",
            "record a {}", "record a { b: b; } record b { a: a; }",
            "record a { x: string[8]; }", "record a { x: u8[0]; }",
            "record a { x: u64[0xffffffff]; }", "record a { x: u8; x: i8; }",
            "const N: u8 = 256;", "const N: i8 = -129;", "const N: u64 = -1;",
            "enum a { x, x }", "flags a { x = 0x80000000, y }",
            "service a { @id(1) f() -> void; }",
            "@id(1) group a { @id(1) b_c() -> void; } @id(2) group a_b { @id(2) c() -> void; }",
            "@id(1) group a { record t { x: u8; } } @id(2) group b { @id(1) f() -> x: a_t; }",
            "@id(1) group a {} @id(2) group A {}",
            "record syscall { nr: u32; }",
            "@id(1) group s { @id(1) f(x: u8) -> void; record f_param { x: i32; } }",
            "@id(1) group s { @id(1) f() -> (a: u8, a: i32); }",
            "@id(1) group s { @id(1) f() -> (a: u8); }",
            "@id(1) group s { @id(1) f() -> x: u8[4]; }",
            "@id(1) group s { @id(1) f() -> string; }",
        ):
            with self.subTest(text=text), self.assertRaises(ValueError):
                self.compile(text)

    def test_reserved_field_names(self):
        for name in ("restrict", "char8_t", "typeof", "typeof_unqual"):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "reserved name"):
                self.compile(f"@id(1) group g {{ @id(1) get({name}: u32) -> void; }}")
        for name in ("INT32_MAX", "UINT_FAST16_MAX", "INT_LEAST8_MIN", "SIZE_MAX",
                     "INTPTR_MIN", "UINTMAX_MAX", "WCHAR_MAX", "PTRDIFF_MAX"):
            for text in ("record r { %s: u32; }", "@id(1) group g { @id(1) get() -> %s: u32; }",
                         "@id(1) group g { @id(1) get(%s: u32) -> void; }"):
                with self.subTest(name=name, text=text), self.assertRaisesRegex(
                        ValueError, "<stdint.h>"):
                    self.compile(text % name)
        # Prefixed constant names do not appear as bare identifiers in C.
        self.compile("const INT32_MAX: u32 = 5; record r { size_max: u8[INT32_MAX]; }")

    def test_guest_reserved_symbols(self):
        for name in ("uint_fast16", "int_least32", "uintmax", "intmax", "intptr",
                     "time", "clock", "max_align"):
            with self.subTest(name=name), self.assertRaisesRegex(
                    ValueError, f"reserved Guest C symbol '{name}_t'"):
                self.compile(f"record {name} {{ n: u32; }}")
        for decl, symbol in (
            ("record INT32_MAX { n: u32; }", "INT32_MAX"),
            ("@id(1) group INT32 { @id(1) MAX() -> void; }", "INT32_MAX"),
            ("@id(1) group INT32 { @id(1) C() -> void; }", "INT32_C"),
            ("@id(1) @profix(UINT) group FAST8 { @id(1) MAX() -> void; }", "UINT_FAST8_MAX"),
            ("@id(1) group thread { @id(1) local() -> void; }", "thread_local"),
            ("@id(1) group syscall { @id(1) exit() -> void; }", "syscall_exit"),
        ):
            with self.subTest(decl=decl), self.assertRaisesRegex(ValueError, symbol):
                self.compile(decl)
        # A prefix resolves a conflict in the flattened name.
        files = self.compile("@id(1) @profix(board) group INT32 { @id(1) MAX() -> void; }")
        self.assertIn("void board_INT32_MAX(void);", files["Call/INT32.h"])

    def test_guest_generated_macros(self):
        for decl, name in (
            ("@id(1) group s { @id(1) f(CALL_MARSHAL_SYSCALL_NR:u32) -> void; }",
             "CALL_MARSHAL_SYSCALL_NR"),
            ("@id(1) group CALL { @id(1) MARSHAL_SYSCALL_NR() -> void; }",
             "CALL_MARSHAL_SYSCALL_NR"),
            ("@id(1) group s { @id(1) f() -> CALL_ID_s_f:u32; }", "CALL_ID_s_f"),
            ("@id(1) group s { enum state { ok } @id(1) f(CASE_s_state_ok:u32) -> void; }",
             "CASE_s_state_ok"),
            ("@id(1) @profix(vm) group s { record data { VM_CONST_s_N:u8; } const N:u8=4; }",
             "VM_CONST_s_N"),
        ):
            with self.subTest(decl=decl), self.assertRaisesRegex(
                    ValueError, f"'{name}' conflicts with a generated Guest macro"):
                self.compile(decl)
        shared = self.root / "shared.vidl"
        shared.write_text("const LIMIT:u32=4;", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "CONST_LIMIT") as caught:
            self.compile('import "shared.vidl";\nrecord r { CONST_LIMIT: u8; }')
        self.assertIn("main.vidl:2:12: error:", str(caught.exception))
        self.assertIn("shared.vidl:1:7: note:", str(caught.exception))

    def test_guest_argument_shadowing(self):
        files = self.compile("record arg_x { n:u32; } @id(1) group s { "
                             "@id(1) f(x_t:u32, data@in:arg_x) -> void; }")
        for path in ("Call/s.h", "Call/s.c"):
            self.assertIn("void s_f(uint32_t arg_x_t_, const arg_x_t *data)", files[path])
        self.assertIn(".x_t = arg_x_t_,", files["Call/s.c"])

    def test_invalid_bindings(self):
        for args in (
            "x: u8[2]", "x: item", "x@out: string[8]", "x@in: string",
            "x@in(n): string[8]", "x@in(1): u32", "x@inout(n): item",
            "x@in: u8[n]", "x@out(1): u8[8]", "x@out(n -> missing): u8[8]",
            "x@in(2 * 5): u8[8]", "x@in(0xffffffffffffffff * 2): u8[8]",
            "x@in(b): u8[8], b: i32", "x@in(b): u8[8], b@out: u32",
            "x@in(b): u8[8], b@in: u32[2]", "x@in(b): u8[8], b: bool",
            "x@in(n -> size): u8[8]", "x@out(n): u8[8]", "x@out(b): u8[8]",
            "x@inout(9): u8[8]", "x@inout(-1): u8[8]", "x@in: item[1 * 2]",
        ):
            with self.subTest(args=args), self.assertRaises(ValueError):
                self.compile("record item { v: u32; } @id(1) group s { @id(1) f("
                             + args + ", n: u32) -> (size: i32, b: bool); }")

    def test_scalar_matrix(self):
        for kind in "i8 u8 i16 u16 i32 u32 i64 u64 f32 f64 bool".split():
            with self.subTest(kind=kind):
                files = self.compile(f"@id(1) group s {{ @id(1) f(a@inout: {kind},"
                                     f" b@inout: {kind}[4]) -> v: {kind}; }}")
                self.assertNotIn("s_f_result_t", files["Call/s.h"])
                self.assertIn("return mr_result;", files["Call/s.c"])
                self.assertIn("*syscall->ret = 0;", files["xvmgen_riscv32.c"])
                if kind != "u8":
                    self.assertIn("\n_exit:\n", files["xvmgen_riscv32.c"])

    def test_multiple_targets(self):
        self.compile("@id(1) group s { @id(1) f(a@in: u16[2]) -> b: u64; }")
        other = self.root / "other.toml"
        text = self.rv32.read_text(encoding="utf-8")
        other.write_text(text.replace("riscv32", "other").replace("little", "big")
                         .replace("word_bytes = 4", "word_bytes = 8"), encoding="utf-8")
        files = compile_vidl(self.source, [self.rv32, other])
        self.assertIn("(intptr_t)(uintptr_t)&mr_param", files["other/Call/s.c"])
        self.assertIn("(int)(uintptr_t)&mr_param", files["riscv32/Call/s.c"])
        self.assertIn("return data[1]", files["xvmgen_other.c"])
        with self.assertRaisesRegex(ValueError, "duplicate ABI"):
            compile_vidl(self.source, [other, other])
        other.write_text(text.replace("param_slots = 7", "param_slots = 2"), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "invalid ABI"):
            compile_vidl(self.source, [other])

    def test_diagnostics(self):
        cases = [
            ("""@id(1) group uart {
    @id(11)
    read(buf@out(sz -> size): u8[128], size: u32) -> size: i32;
}""", ":3:18: error: undefined name 'sz'", "named constants", None),
            ("""@id(1) group uart {
    @id(11)
    read(buf@out(size -> size): u8[size], size: u32) -> size: i32;
}""", ":3:36: error: array capacity must be a compile-time constant",
             "'size' is a runtime parameter", None),
            ("""@id(1) group sys {
    @id(1) get() -> (status: i32, errno: i32);
}""", ":2:35: error: 'errno' conflicts with a C library macro",
             "choose another name", None),
            ("""@id(1) group a {
    @id(9) read() -> void;
    @id(9) write() -> void;
}""", ":3:5: error: duplicate action ID 9", "ID 9 is already used by 'a_read'",
             ":2:5: note: ID 9 is already used by 'a_read'"),
            ("""@id(1) group a {
    record r { x: u8; }
    @id(1) f(x: u8, x: u8) -> void;
}""", ":3:21: error: duplicate parameter 'x'", "previously declared here",
             ":3:14: note: 'x' was previously declared here"),
            ("""@id(1) group a {
    @id(1) f(b@out(n -> m): u8[8], n: u32) -> n: i32;
}""", ":2:25: error: output length 'm' does not name a result",
             "declare it after '->'", None),
            ("""@id(1) group a {
    @id(1) f(b@out(n -> m): u8[8], n: i32) -> m: u32;
}""", ":2:20: error: length input 'n' must be an unsigned integer input",
             "signed type i32", None),
        ]
        for text, message, hint, note in cases:
            with self.subTest(message=message), self.assertRaises(ValueError) as caught:
                self.compile(text)
            error = str(caught.exception)
            self.assertIn(message, error)
            self.assertIn("    ", error)
            self.assertIn("^", error)
            self.assertIn(hint, error)
            if note:
                self.assertIn(note, error)

    def test_cli_output_conflicts(self):
        for group, directory in (("file", "User/Call"), ("xvmgen_riscv32", "components/xvmgen")):
            with self.subTest(group=group):
                self.source.write_text(f"@id(1) group {group} {{ @id(1) get() -> void; }}",
                                       encoding="utf-8")
                stub = self.root / directory / f"{group}.c"
                stub.parent.mkdir(parents=True, exist_ok=True)
                stub.write_bytes(b"/* user-owned */")
                result = subprocess.run(
                    [sys.executable, "-B", SCRIPTS / "vidlc", self.source,
                     "--stub-dir", stub.parent], cwd=self.root, capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("conflicting output path", result.stderr)
                self.assertEqual(stub.read_bytes(), b"/* user-owned */")
                self.assertFalse((self.root / "include/mrX/xvmgen/mr_xvmgen.h").exists())

    def test_cli(self):
        cmd = [sys.executable, "-B", SCRIPTS / "vidlc", "--inc-dir", "inc",
               "--src-dir", "src", "--guest-inc-dir", "guest/inc",
               "--guest-src-dir", "guest/src", "--stub-dir", "User/Syscall"]
        result = subprocess.run(cmd + ["--empty"], cwd=self.root, check=True,
                                capture_output=True, text=True)
        self.assertIn("Updated:", result.stdout)
        self.assertIn("Summary: 2 updated, 0 unchanged", result.stdout)
        source = self.root / "src/xvmgen_riscv32.c"
        self.assertIn("return -MR_ENOSYS;", source.read_text())
        files = self.compile("@id(1) group s { @id(1) f() -> void; }\n"
                             "@id(2) group u { @id(1) g() -> void; }")
        first = subprocess.run(cmd + [self.source], cwd=self.root, check=True,
                               capture_output=True, text=True)
        self.assertIn("Updated: src/xvmgen_riscv32.c", first.stdout.replace("\\", "/"))
        self.assertIn("Summary: 8 updated, 0 unchanged", first.stdout)
        for path, text in files.items():
            if path.startswith("Call/") or "/Call/" in path:
                directory = "guest/inc" if path.endswith(".h") else "guest/src"
            else:
                directory = "inc" if path.endswith(".h") else "src"
            self.assertEqual((self.root / directory / path).read_bytes(), text.encode())
        for group in ("s", "u"):
            stub_text = (self.root / "User/Syscall" / f"{group}.c").read_text()
            self.assertIn("#if defined(MR_USE_COMPONENT_XVM_MARSHAL)", stub_text)
            self.assertIn(f"MR_XVM_SYSCALL({group}, ", stub_text)
            self.assertIn("@param[in] priv The syscall private data.", stub_text)
            self.assertIn("return -MR_ENOSYS;", stub_text)
        stub = self.root / "User/Syscall/s.c"
        original = stub.read_bytes()
        self.assertIn(b"Auto-generated by vidlc. Do not edit", original)
        stub.write_text("/* stale template */\n", encoding="utf-8")
        second = subprocess.run(cmd + [self.source], cwd=self.root, check=True,
                                capture_output=True, text=True)
        self.assertIn("Summary: 1 updated, 7 unchanged", second.stdout)
        self.assertEqual(stub.read_bytes(), original)
        self.source.write_text("@id(1)\ngroup s { @id(2) f() -> x: unknown; }", encoding="utf-8")
        result = subprocess.run(cmd + ["-i", self.source], cwd=self.root, capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("main.vidl:2:28: error: unknown type 'unknown'", result.stderr)
        self.assertIn("hint:", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        self.assertEqual(source.read_text(), files["xvmgen_riscv32.c"])
        self.assertEqual(stub.read_bytes(), original)
        self.source.write_text("@id(1) group s { @id(2) next() -> void; }")
        subprocess.run(cmd + [self.source], cwd=self.root, check=True, capture_output=True)
        self.assertIn("MR_XVM_SYSCALL(s, next)", stub.read_text())
        self.assertNotIn("MR_XVM_SYSCALL(s, f)", stub.read_text())

    def test_cpp_guard(self):
        files = self.compile("@id(1) group s { @id(1) f(a@out: u16[2]) -> v: u32; }")
        header = files["Call/s.h"]
        self.assertNotIn("VIDLC_STATIC_ASSERT", header)
        self.assertNotIn("#include <stddef.h>", header)
        self.assertIn("#include <stdint.h>", header)
        self.assertIn('extern "C" {', header)
        self.assertLess(header.index('extern "C" {'), header.index("uint32_t s_f"))
        self.assertIn("#ifdef __cplusplus\n}", header)

    def test_guest_layout(self):
        files = self.compile("const LIMIT: u32 = 8; record item { v: u64; }"
                             "@id(1) group s { @id(1) f(x@in: item) -> void; }")
        header = files["Call/s.h"]
        source = files["Call/s.c"]
        host = files["mr_xvmgen.h"]
        backend = files["xvmgen_riscv32.c"]
        banner = "/* ================================ s/f"
        self.assertNotIn("Call/_shared.h", files)
        self.assertIn("/* Auto-generated by vidlc. Do not edit */", header)
        self.assertRegex(header, r"#define CONST_LIMIT\s+\(8U\)")
        self.assertIn("typedef struct item {", header)
        self.assertNotIn("VIDLC_STATIC_ASSERT", header)
        self.assertIn("#ifndef __VIDLC_SHARED_TYPES__\n"
                      "#define __VIDLC_SHARED_TYPES__\n/*", header)
        self.assertIn("} item_t;\n#endif /* __VIDLC_SHARED_TYPES__ */", header)
        self.assertNotIn("#include \"Call/_shared.h\"", header)
        self.assertIn("#ifndef __CALL_S_H__", header)
        self.assertIn(banner, header)
        self.assertRegex(source, r"#define CALL_ID_s_f\s+\(0x00010001U\)")
        self.assertNotIn("CALL_ID_", header)
        self.assertNotIn("CALL_MARSHAL_SYSCALL_NR", header)
        self.assertNotIn("MR_XVM_MARSHAL_SYSCALL_NR", header)
        for line in (header + source).splitlines():
            if line.startswith("#define CONST_LIMIT"):
                self.assertEqual(line.index("("), 40)
            if line.startswith("#define CALL_ID_s_f"):
                self.assertEqual(line.index("("), 40)
            if line.startswith("#define CALL_MARSHAL_SYSCALL_NR"):
                self.assertEqual(line.index("("), 40)
        self.assertNotIn("s_f_param", header)
        self.assertIn("void s_f(const item_t *x);", header)
        self.assertIn('#include "Call/s.h"\n#include "Lib/syscall.h"', source)
        self.assertIn("/* Auto-generated by vidlc. Do not edit */", source)
        self.assertIn(banner, source)
        self.assertIn("/* Auto-generated by vidlc. Do not edit */", host)
        self.assertIn("#ifndef __MR_XVMGEN_H__", host)
        self.assertIn("#include <mrX/libc/mr_errno.h>", host)
        self.assertIn("#if defined(MR_USE_COMPONENT_XVM_MARSHAL)", host)
        self.assertIn("#define MR_XVM_MARSHAL_SYSCALL_NR       (1U)", host)
        self.assertNotIn("\n\n#endif /* defined(MR_USE_COMPONENT_XVM_MARSHAL) */", host)
        self.assertLess(host.index('extern "C" {'), host.index("struct mr_xvm;"))
        self.assertLess(host.index("struct mr_xvm;"), host.index("typedef struct mr_xvm_item"))
        self.assertIn("/* ================================ STRUCT/item", host)
        self.assertIn(banner, host)
        self.assertIn("/* Auto-generated by vidlc. Do not edit */", backend)
        self.assertIn(banner, backend)
        self.assertIn("#if defined(MR_USE_COMPONENT_XVM_MARSHAL)", backend)
        self.assertNotIn("#include <mrX/libc/mr_errno.h>", backend)
        self.assertIn("#endif /* MR_CFG_XVM_SYSCALL_PARAM_NUM < 3 */", backend)
        self.assertIn("/* ================================ HELPERS ==========", backend)
        self.assertIn("/* ================================ CODEC ", backend)
        self.assertIn("/* ================================ MARSHAL ", backend)
        self.assertNotIn("MR_USE_COMPONENT_XVM_RISCV32", backend)
        for line in header.splitlines():
            if line.strip() == "#endif":
                self.fail("Guest header #endif missing comment")
        for comment in ("/* Check parameter */", "/* Map parameters */",
                        "/* Prepare buffers */", "/* Call user entry */"):
            self.assertIn(comment, backend)
        self.assertIn("mr_err_t ret;", backend)
        self.assertIn("if (ret != 0) {", backend)
        self.assertNotIn("if (err)", backend)
        self.assertNotIn("cleanup:", backend)
        self.assertIn(
            "        case MR_XVM_ID_s_f: {\n"
            "            return xvm_vidl_marshal_s_f(xvm, syscall, priv);\n"
            "        }", backend)
        self.assertIn("        default: {\n"
                      "            return -MR_ENOSYS;\n"
                      "        }", backend)
        for comment in ("/* Check syscall number */", "/* Check action */",
                        "/* Dispatch action */"):
            self.assertIn(comment, backend)
        self.assertIn("if (syscall->nr != MR_XVM_MARSHAL_SYSCALL_NR) {",
                      backend)
        self.assertIn("if (!syscall->param[0]) {", backend)
        self.assertIn("if (*syscall->param[0] > MR_UINT32_MAX) {", backend)
        self.assertIn("switch ((mr_uint32_t)*syscall->param[0]) {", backend)
        self.assertIn("/* Call syscall */", source)
        self.assertIn("syscall3(CALL_MARSHAL_SYSCALL_NR, CALL_ID_s_f,", source)
        self.assertNotIn("MR_XVM_MARSHAL_SYSCALL_NR", source)


if __name__ == "__main__":
    unittest.main()
