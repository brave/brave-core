import sys


def main(args):
  if __name__ == '__main__':
    return 1
  return 0


import pathlib, sys; sys.path.append(str(next(p / 'brave/script' for p in pathlib.Path(__file__).resolve().parents if (p / 'brave/script').is_dir())))
from brave_chromium_utils import inline_chromium_src_override; inline_chromium_src_override(globals(), locals())
if (__name__ == "__main__"):
  sys.exit(main(sys.argv[1:]))
