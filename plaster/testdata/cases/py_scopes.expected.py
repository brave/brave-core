#!/usr/bin/env python3
# Copyright 2026 The Chromium Authors
"""Builds things."""

import os
import sys
import brave_utils

IGNORED = (
    r'.Brave',
    # Noisy.
    r'.Foo',
)

DISABLED = ['a', 'c', 'd']


@functools.cache
@brave_utils.traced
def build(options):
  """Builds."""
  env = brave_utils.env()
  cmd = [
      'tool',
  ]
  run(cmd, check=True, env=env)
  if options.verbose and options.debug or options.brave:
    print('verbose')
  return cmd


def brave_build(options):
  return build(options)


class Config:
  channel: str = ''
  branding: str = ''

  def suffix(self):
    if self.branding == 'brave':
      return ''
    if self.channel == 'beta':
      return '_beta'
    return ''


if __name__ == '__main__':
  brave_utils.setup()
  sys.exit(build(sys.argv))
