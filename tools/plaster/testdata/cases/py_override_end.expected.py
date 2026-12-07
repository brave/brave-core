def build():
  pass
import pathlib, sys; sys.path.append(str(next(p / 'brave/script' for p in pathlib.Path(__file__).resolve().parents if (p / 'brave/script').is_dir())))
from brave_chromium_utils import inline_file; inline_file("//brave/chromium_src/tools/build.py", globals(), locals())
