"""Check the XVM packages and the installed vidlc command in a private project."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class PackageTests(unittest.TestCase):
    def test_syscall_slot_range(self):
        import kconfiglib

        config = kconfiglib.Kconfig(str(ROOT / "include/Kconfig"), warn=False)
        config.syms["MR_USE_COMPONENT_XVM"].set_value("y")
        slots = config.syms["MR_CFG_XVM_SYSCALL_PARAM_NUM"]
        for marshal, minimum in (("y", 3), ("n", 1)):
            config.syms["MR_USE_COMPONENT_XVM_MARSHAL"].set_value(marshal)
            for count in (0, 1, 2, 3, 64, 65):
                with self.subTest(marshal=marshal, count=count):
                    slots.set_value(str(count))
                    self.assertEqual(slots.str_value == str(count), minimum <= count <= 64)

    def test_core_and_isa_lifecycle(self):
        # The shared runner invokes unittest from the selected mrX checkout.
        framework = Path.cwd()
        if not (framework / "scripts/plugins/package").is_dir():
            framework = ROOT.parent / "mrX"
        if not (framework / "scripts/plugins/package").is_dir():
            self.skipTest("Run ci/run.py --mrx DIR to select a framework")
        with tempfile.TemporaryDirectory() as tmp:
            project = Path(tmp)
            shutil.copytree(framework / "scripts", project / "scripts",
                            ignore=shutil.ignore_patterns("__pycache__", "tests"))

            def cli(*args):
                subprocess.run([sys.executable, "-B", "scripts", *args],
                               cwd=project, check=True, timeout=60)

            cli("package", "install", ROOT)
            core = project / "components/xvm"
            isa = core / "isa/riscv32"
            self.assertFalse(isa.exists())
            for guide in ("README.md", "README_en.md", "documents/README.md", "documents/vidlc.md"):
                self.assertTrue((core / guide).is_file(), guide)

            interface = ROOT / "tests/syscall.vidl"
            cli("vidlc", interface, "--stub-dir", "User/Syscall")
            subprocess.run([sys.executable, "-B", ROOT / "scripts/vidlc", interface,
                            "--inc-dir", "reference", "--src-dir", "reference",
                            "--guest-inc-dir", "reference", "--guest-src-dir", "reference",
                            "--stub-dir", "reference"],
                           cwd=project, check=True, timeout=60)
            outputs = ("include/mrX/xvmgen/mr_xvmgen.h", "components/xvmgen/xvmgen_riscv32.c")
            for output in outputs:
                self.assertEqual((project / output).read_bytes(),
                                 (project / "reference" / Path(output).name).read_bytes())
            guest = {"file.h": "Include/Call/file.h", "sys.h": "Include/Call/sys.h",
                     "file.c": "User/Call/file.c", "sys.c": "User/Call/sys.c"}
            for name, output in guest.items():
                self.assertEqual((project / output).read_bytes(),
                                 (project / "reference/Call" / name).read_bytes())
            for group in ("file", "sys"):
                output = Path("reference") / f"{group}.c"
                self.assertIn(b"return -MR_ENOSYS;", (project / output).read_bytes())

            cli("package", "install", ROOT, "--path", "isa/riscv32")
            cli("package", "status", "--check")
            self.assertTrue((isa / "riscv32.c").is_file())
            self.assertTrue((isa / "README.md").is_file())
            for path in ("ci", "tests", "isa/riscv32/Compiler", "isa/riscv32/Project"):
                self.assertFalse((core / path).exists(), path)
            cli("package", "uninstall", "xvm-isa-riscv32")
            self.assertFalse((isa / "riscv32.c").exists())
            cli("package", "status", "xvm", "--check")
            cli("vidlc", "--help")
            cli("package", "uninstall", "xvm")
            self.assertFalse((core / "scripts/vidlc/__init__.py").exists())
            commands = subprocess.check_output([sys.executable, "-B", "scripts", "list"],
                                               cwd=project, timeout=60)
            self.assertNotIn(b"vidlc", commands)
            for output in outputs:
                self.assertTrue((project / output).is_file(), output)

            # Reconfigured projects still collect generated sources after uninstall.
            self.assertFalse((project / "include/mrX/components/xvm/mr_xvm.h").exists())
            (project / "include/mrX/mr_config.h").write_text("/* XVM disabled */\n")
            sources = [outputs[1], "User/Syscall/file.c", "User/Syscall/sys.c"]
            for source in sources:
                self.assertIn("#include <mrX/mr_config.h>\n"
                              "#if defined(MR_USE_COMPONENT_XVM_MARSHAL)\n"
                              "#include <mrX/components/xvm/mr_xvm.h>",
                              (project / source).read_text(encoding="utf-8"))
            cc = shutil.which("gcc") or shutil.which("clang")
            if cc:
                env = os.environ.copy()
                env["PATH"] = str(Path(cc).parent) + os.pathsep + env["PATH"]
                subprocess.run([cc, "-Iinclude", "-fsyntax-only", *sources],
                               cwd=project, env=env, check=True, timeout=60)


if __name__ == "__main__":
    unittest.main()
