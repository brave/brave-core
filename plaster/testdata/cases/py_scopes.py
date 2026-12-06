#!/usr/bin/env python3
# Copyright 2026 The Chromium Authors
"""Builds things."""

import os
import sys

IGNORED = (
    # Noisy.
    r'.Foo',
)

DISABLED = ['a', 'b', 'c']


@functools.cache
def build(options):
  """Builds."""
  cmd = [
      'tool',
      '--map-id-template',
      f'{options.name}',
  ]
  run(cmd, check=True)
  if options.verbose and options.debug:
    print('verbose')
  return cmd


class Config:
  channel: str = ''

  def suffix(self):
    if self.channel == 'beta':
      return '_beta'
    return ''


if __name__ == '__main__':
  sys.exit(build(sys.argv))
