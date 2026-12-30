#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
XVM VIDL compiler and mrX plugin entry point.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from pathlib import Path
from tempfile import NamedTemporaryFile

from .abi import ABI
from .analysis import Program
from .backend import Source
from .frontend import Schema, parse
from .headers import common_header, guest_files, stub_files


def create_plugin(services):
    """Keep framework imports optional for standalone compilation."""
    from framework.plugin import Plugin
    from .command import VidlcCommand

    del services
    return Plugin(name="vidlc", version="1.0.0", description=VidlcCommand.spec.description,
                  commands=(VidlcCommand(),))


def compile_vidl(path: Path | None, abi_paths=(),
                 marshal_syscall_nr=1) -> dict[str, str]:
    """Compile all requested targets before publishing any output."""
    if type(marshal_syscall_nr) is not int or not 1 <= marshal_syscall_nr <= 0x7fffffff:
        raise ValueError("marshal syscall number must be in range 1..2147483647")
    schema = parse(path) if path else Schema()
    files = {"mr_xvmgen.h": common_header(schema, marshal_syscall_nr)}
    targets = set()
    paths = list(abi_paths) or [Path(__file__).with_name("riscv32.toml")]
    for abi_path in paths:
        abi = ABI(abi_path, schema)
        if abi.name in targets:
            raise ValueError(f"{abi_path}: duplicate ABI {abi.name}")
        targets.add(abi.name)
        program = Program(schema, abi)
        files[f"xvmgen_{abi.name}.c"] = Source(program).render()
        prefix = f"{abi.name}/" if len(paths) > 1 else ""
        for name, text in guest_files(schema, abi, marshal_syscall_nr):
            files[prefix + name] = text
    return files


def compile_stubs(path: Path | None) -> dict[str, str]:
    """Build Host callback stubs without touching the output directories."""
    schema = parse(path) if path else Schema()
    return {f"{group}.c": text for group, text in stub_files(schema)}


def write_output(path: Path, text: str) -> bool:
    """Atomically publish a binding and report whether its contents changed."""
    path.parent.mkdir(parents=True, exist_ok=True)
    data = text.encode("utf-8")
    if path.is_file() and path.read_bytes() == data:
        return False
    stream = NamedTemporaryFile(dir=path.parent, delete=False)
    tmp = Path(stream.name)
    try:
        with stream:
            stream.write(data)
        tmp.replace(path)
    finally:
        tmp.unlink(missing_ok=True)
    return True


def create_stub(path: Path, text: str) -> bool:
    """Create a new callback stub without ever replacing an existing file."""
    path.parent.mkdir(parents=True, exist_ok=True)
    try:
        with path.open("xb") as stream:
            stream.write(text.encode("utf-8"))
    except FileExistsError:
        return False
    return True
