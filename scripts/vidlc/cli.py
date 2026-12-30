#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Shared command-line options and output handling for vidlc.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from argparse import Action, ArgumentParser, Namespace
from pathlib import Path

from . import compile_stubs, compile_vidl, create_stub, write_output

DESCRIPTION = "Compile VIDL syscalls into XVM C code"


def configure(parser: ArgumentParser) -> tuple[Action, ...]:
    """Declare arguments once and return the actions accepting paths."""
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--empty", action="store_true", help="Generate an empty interface")
    return (
        inputs.add_argument("file", nargs="?", type=Path, help="Root .vidl file"),
        inputs.add_argument("-i", "--input", type=Path, help="Root .vidl file"),
        parser.add_argument("--abi", type=Path, action="append", default=[],
                            help="ABI TOML file (repeatable; default: riscv32)"),
        parser.add_argument("--inc-dir", type=Path, default=Path("include/mrX/xvmgen"),
                            help="Header output directory (default: %(default)s)"),
        parser.add_argument("--src-dir", type=Path, default=Path("components/xvmgen"),
                            help="C source output directory (default: %(default)s)"),
        parser.add_argument("--guest-inc-dir", type=Path, default=Path("Include"),
                            help="Guest header root; emits <dir>/Call/ (default: Include)"),
        parser.add_argument("--guest-src-dir", type=Path, default=Path("User"),
                            help="Guest source root; emits <dir>/Call/ (default: User)"),
        parser.add_argument("--stub-dir", type=Path, default=None,
                            help="Host callback stub directory (never overwrites files)"),
        parser.add_argument("--marshal-syscall-nr", type=int, default=1,
                            help="Guest marshal syscall number (default: %(default)s)"),
    )


def generate(args: Namespace, resolve, write) -> None:
    """Resolve inputs and publish the generated files."""
    source = args.input or args.file
    root = resolve(source) if source else None
    files = compile_vidl(root, [resolve(p) for p in args.abi],
                         args.marshal_syscall_nr)
    stubs = compile_stubs(root) if args.stub_dir is not None else {}
    # Resolve all destinations before replacing any binding, including user-owned stubs.
    bindings = []
    for name, text in files.items():
        if name.startswith("Call/") or "/Call/" in name:
            directory = args.guest_inc_dir if name.endswith(".h") else args.guest_src_dir
        else:
            directory = args.inc_dir if name.endswith(".h") else args.src_dir
        bindings.append((resolve(directory) / name, text))
    templates = [(resolve(args.stub_dir) / name, text) for name, text in stubs.items()]
    destinations = set()
    for output, _ in bindings + templates:
        path = output.resolve()
        if path in destinations:
            raise ValueError(f"conflicting output path: {output}")
        destinations.add(path)

    updated = unchanged = 0
    for output, text in bindings:
        if write_output(output, text):
            updated += 1
            write(f"Updated: {output}")
        else:
            unchanged += 1
            write(f"Unchanged: {output}")
    write(f"Summary: {updated} updated, {unchanged} unchanged")
    if args.stub_dir is not None:
        created = kept = 0
        for output, text in templates:
            if create_stub(output, text):
                created += 1
                write(f"Created: {output}")
            else:
                kept += 1
                write(f"Skipped: {output} (already exists)")
        write(f"Stubs: {created} created, {kept} skipped")
