# brave_translate_kit

A TranslateKit library for Chromium's on-device translation (the Translator
API). It runs Firefox Translations models converted to TFLite. Brave's page
translation (`mozilla_translate_adapter.js`) uses it when `Translator.create()`
succeeds for the page's language pair, and falls back to the remote backend
otherwise.

Language packs will be served by the backend. For now, make one locally:

```sh
python3.12 -m venv venv && venv/bin/pip install tensorflow==2.18.* onnx numpy
venv/bin/python make_language_pack.py /path/to/en_ru  # en-ru and ru-en
```

Build `//brave/components/translate/translate_kit:brave_translate_kit`, then
run the browser with:

```
--enable-features=TranslationAPI
--translate-kit-binary-path=<out>/brave_translate_kit.so  # Linux: lib*.so

--translate-kit-packages=en,ru,/path/to/en_ru
```

With `--translate-kit-binary-path`, pages translate on device only: no
fallback to the remote backend. `--forced-translate-language=ru` translates
every page to Russian on load, with no UI (e.g. for Playwright).

Chromium reports a pair outside the accept languages as `downloadable`, and
then `create()` needs a user gesture. So add the page language (e.g. Russian)
to the browser languages.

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

