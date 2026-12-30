#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Compile XVM VIDL interfaces from the mrX command line.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from argparse import ArgumentParser, Namespace

from framework.command import Command, CommandResult, CommandSpec
from framework.completion import DIRECTORY_COMPLETION, FILE_COMPLETION, attach_path_completion
from framework.context import CommandContext
from .cli import DESCRIPTION, configure, generate


class VidlcCommand(Command):
    """Expose the standalone compiler through the mrX command contract."""

    spec = CommandSpec(name="vidlc", description=DESCRIPTION)

    def configure(self, parser: ArgumentParser) -> None:
        """Share argument definitions with the standalone entry point."""
        for action in configure(parser):
            kind = DIRECTORY_COMPLETION if action.dest.endswith("_dir") else FILE_COMPLETION
            attach_path_completion(action, kind)

    def execute(self, context: CommandContext, arguments: Namespace) -> CommandResult:
        """Generate headers and marshal sources relative to the session directory."""
        try:
            generate(arguments, context.resolve_path, context.console.write)
        except (OSError, ValueError, RecursionError) as exc:
            return CommandResult.failure(str(exc), code="VIDLC_FAILED")
        return CommandResult.success()
