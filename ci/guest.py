"""Build a guest image in the framework's private test directory."""

import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys


def build_guest(header: Path):
    """Compile the guest with the same syscall wrappers as the RV32 project."""
    root = Path(__file__).resolve().parents[1]
    project = header.resolve().parents[3]
    gcc = shutil.which("riscv64-unknown-elf-gcc") or shutil.which("riscv-none-elf-gcc")
    if not gcc:
        raise SystemExit("--rv32-guest requires a RISC-V bare-metal GCC and objcopy")
    env = os.environ.copy()
    env["PATH"] = str(Path(gcc).parent) + os.pathsep + env["PATH"]
    subprocess.run([
        gcc, "-march=rv32i", "-mabi=ilp32", "-msmall-data-limit=0", "-Os",
        "-nostdlib", "-ffreestanding", "-Wall", "-Wextra", "-Werror",
        "-I", root / "isa/riscv32/Project/Include", "-I", project / "Include",
        "-Wl,-Ttext=0,-e,_start", "-x", "c", root / "tests/rv32_guest.c.in",
        *sorted((project / "User/Call").glob("*.c")), "-o", "guest.elf",
    ], env=env, check=True)
    objcopy = Path(gcc).with_name(Path(gcc).name.replace("-gcc", "-objcopy"))
    subprocess.run([objcopy, "-O", "binary", "guest.elf", "guest.bin"],
                   env=env, check=True)
    image = Path("guest.bin").read_bytes()
    # ELF32 little-endian e_entry: GCC can place helpers before _start.
    entry, = struct.unpack_from("<I", Path("guest.elf").read_bytes(), 24)
    data = ", ".join(map(str, image))
    header.write_text(
        f"#define VIDL_GUEST_ENTRY {entry}U\nstatic const mr_uint8_t guest_image[] = {{{data}}};\n",
        encoding="ascii")


if __name__ == "__main__":
    build_guest(Path(sys.argv[1]))
