# brave_translate_kit

The on-device translation engine of Brave. It runs Firefox Translations models
converted to TFLite, behind Chromium's TranslateKit C interface
(`components/on_device_translation/service/translate_kit_structs.h`, stable:
changes must be backwards compatible). Brave's page translation
(`mozilla_translate_adapter.js`) uses it when `Translator.create()` succeeds for
the page's language pair, and falls back to the remote backend otherwise.

The engine is linked into the browser binary (`:translate_kit`). There is no
library file to ship, download or find:

- `TranslateKitLibrarySource::Create()` returns `BuiltInLibrarySource`
  (`//brave/browser/translate`) when `--translate-kit-binary-path` is not set.
  Its library path is the constant `brave:built-in` (`built_in_path.h`).
- The service launcher passes no `--translate-kit-binary-path` and preloads no
  library for that path.
- In the service process, `TranslateKitClient` (`lib_` is a
  `brave_translate::TranslateKitLibrary`) loads no library without a path, and
  takes the 8 functions from `GetBuiltInFunction()` in place of `dlsym()`.
- With `--translate-kit-binary-path=<file>` Chromium loads that file as before
  (tests use Chromium's mock library this way).

Language packs will be served by the backend. For now, make one locally:

```sh
python3.12 -m venv venv && venv/bin/pip install tensorflow==2.18.* onnx numpy
venv/bin/python make_language_pack.py /path/to/en_ru  # en-ru and ru-en
```

Run the browser with:

```
--enable-features=TranslationAPI
--translate-kit-packages=en,ru,/path/to/en_ru
```

`--translate-kit-packages` is only for development packs.

## Development library

`:brave_translate_kit_dev` wraps the engine as a library with the C interface
(`brave_translate_kit_dev_lib.cc`), for benchmark tools that `dlopen()` it and
for testing the library path. It is not built by default
(`pnpm run build Static --target=brave/components/translate/translate_kit:brave_translate_kit_dev`).
Load it with `--translate-kit-binary-path=<out>/brave_translate_kit_dev.so`
(`lib*.so` on Linux).

## Models

The same checkpoints as Firefox desktop (Remote Settings
translations-models-v2):

- ru-en 3.1 (base-memory): the HF ONNX export that make_language_pack.py
  downloads.
- en-ru 3.0 (base): not on HF. Its float checkpoint is
  `models/en-ru/student_base_AYqN3ysXRp2EGkEqeaA5Rg/student-finetuned/final.model.npz.best-chrf.npz`
  in the bucket `moz-fx-translations-data--303e-prod-translations-data`; the
  run's `exported/model.enru.intgemm.alphas.bin` is Firefox's file (sha256
  0ef9a209...). Export it to ONNX with the HF repo's `conversion/` scripts
  (torch, onnxruntime 1.22 `quantize_dynamic`; with torch >= 2.9 pass
  `dynamo=False` to `torch.onnx.export`), put the ONNX files and the vocab in
  `<pack>/en-ru/onnx/`, then run `make_language_pack.py <pack> en-ru`.
