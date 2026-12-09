Use this directory to add modifications to any chromium settings element.
Steps to take:
- Create a module that modifies the upstream Lit element, depending on what you want to change:
   - CSS style? Use `injectStyle` from `//resources/brave/lit_overriding.js`.
   - Template, properties or functions? See [WebUI Overriding](../../../../docs/webui_overriding.md) (Lit Mangling, Lit Properties, Lit Functions).
- Import the module from `index.ts` inside this directory.
- Add the module to `brave_settings_ts_files` in `browser/resources/settings/sources.gni`.
