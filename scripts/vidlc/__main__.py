#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Standalone XVM VIDL compiler.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from argparse import ArgumentParser
from pathlib import Path
import sys

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from vidlc.cli import DESCRIPTION, configure, generate
else:
    from .cli import DESCRIPTION, configure, generate


def main() -> int:
    """Run without an installed mrX framework."""
    parser = ArgumentParser(prog="vidlc", description=DESCRIPTION)
    configure(parser)
    try:
        generate(parser.parse_args(), Path, print)
    except (OSError, ValueError, RecursionError) as exc:
        print(f"vidlc: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
