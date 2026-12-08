# Overriding Upstream WebUIs

Currently, there are a number of ways to override upstream WebUIs. Which one you
want will depend on what you're trying to do, and how the upstream WebUI is
implemented.

## chromium_src overrides

This is probably the simplest approach. Similarly to our C++ overrides just add
a new file at the same path but in the `chromium_src` directory and it will
replace the upstream version of the file. The upstream version can be imported
via `./<filename>-chromium.<ext>` if you need to reexport something from it.

**Note:** You don't need to reexport upstream stuff if you're completely
replacing it.

Similarly to C++ `chromium_src` overrides should be as minimal as possible to
provide the hooks Brave needs. When you need to do something more substantial
you should [add a new target](#adding-new-files) and make most of your changes
there. This makes code easier to follow, and means you don't have to jump back
and forward between `chromium_src` and `brave` files. As a bonus, it means you
won't need `chromium_src` approvals most of the time!

### Example Typescript

```ts
// in chromium_src/path/to/file.ts
import { frob as frobChromium } from './file-chromium.js'

// export everything from upstream
export * from './file-chromium.js'

// in Brave, all frobs are twice as good.
export function frob() {
  return frobChromium() * 2
}
```

### Example CSS

Note: This is slightly different depending on whether you're overriding a Lit
CSS file or a Polymer CSS file (you need to make sure `type` is correct in the
`css_wrapper_metadata`)

```css
/* in chromium_src/path/to/file.css */

/* #css_wrapper_metadata_start
 * #type=style-lit
 * #import=./file-chromium.css.js
 * #scheme=relative
 * #css_wrapper_metadata_end */

:host {
  background: hotpink;
}
```

## Lit Functions

Adding a new function to a Lit component can be complicated because the types
for the HTML template depend on what's exported, so naively super classing the
upstream component does not work. The best approach is to use
[declaration merging](https://www.typescriptlang.org/docs/handbook/declaration-merging.html)
and modify the prototype of the upstream class.

```ts
import { FancyElement } from './fancy-chromium.js'

declare module './fancy-chromium.js' {
  interface FancyElement {
    isBraveAndFancy: () => boolean
  }
}

FancyElement.prototype.isBraveAndFancy = () => true

export * from './fancy-chromium.js'
```

See [this PR](https://github.com/brave/brave-core/pull/29598/files) for a real
example.

## Lit Properties

Similarly to the above, adding a new property to a Lit component isn't
straightforward. The easiest way requires patching out the
`customElements.define` call in the upstream component and replacing the
component:

```ts
import { FancyElement as FancyElementChromium } from './fancy-chromium.js'

declare module './fancy-chromium.js' {
  // Note: This one is still `FancyElement` to get declaration merging to work.
  // This is required so that the `getHtml` function gets the correct `this` type.
  interface FancyElement {
    isBraveAndFancy: boolean
  }
}

// Override the upstream element
class FancyElement extends FancyElementChromium {
  static override get properties() {
    return {
      ...super.properties,
      // Make sure we mark the property as reactive
      isBraveAndFancy: { type: Boolean },
    }
  }

  // Note: Even though the accessor isn't overriding something from
  // upstream we need to mark it as overriding because in our
  // declaration merge we've said that this property exists there.
  override accessor isBraveAndFancy: boolean = true
}

export { FancyElement }
export * from './fancy-chromium.js'

// Define the element as our element. Note: You'll need to patch this
// line out of the upstream file.
customElements.define(FancyElement.is, FancyElement)
```

> [!WARNING]
>
> The `...super.properties` spread is needed to keep the getter's return type
> compatible with the upstream class, but it also makes Lit re-create accessors
> for the upstream properties, against the subclass prototype. Finding no own
> accessor there to wrap, Lit gives each of them a disconnected one backed by
> fresh storage, so whatever upstream's class-field initializers wrote is lost:
> the property reads back `undefined` until something reassigns it. Properties
> that are reassigned before they are first read self-heal; ones that only ever
> get their initializer's value never do. Assign those explicitly in the
> subclass constructor. Redeclaring them as fields is not a fix: for a
> `protected` upstream member that gives it a new declaring class, which breaks
> the type interchangeability the declaration merge relies on.

## Lit Mangling

Unfortunately, the above strategies don't work for modifying Lit HTML. To modify
a Lit HTML template we need a way to directly modify the source file. This is
done with a Lit mangler.

A Lit mangler is a [`plaster`](./plaster.md) backend: it generates a committed
patch that is applied to the upstream source at `npm run sync`, just like any
other patch. You author the mangler, run a command to (re)generate the patch,
and commit both.

Create a file next to the other `rewrite/` plasters, mirroring the upstream
path. For `path/to/your/file.html.ts` that is
`rewrite/path/to/your/file.html.ts.lit_mangler.ts`.

Some elements have no checked-in `.html.ts`; upstream keeps a plain
`path/to/your/file.html` that `html_to_wrapper` turns into one at build time.
Mangle the `.html` instead — `rewrite/path/to/your/file.html.lit_mangler.ts` —
whose patch is applied before the wrapper is generated. The mangler treats the
whole file as the root template, so everything below works the same way.

```ts
import { mangle } from 'lit_mangler'

mangle(
  (element) => {
    element.textContent = element.textContent.replaceAll('Chrome', 'Brave')
  },
  (literal) => literal.text.includes("id='thing-i-want-to-edit'"),
)
```

Then generate the patch:

```sh
# Regenerates patches/<dashed-source-path>.patch from the mangler.
tools/cr/plaster.py apply

# Dry-run: fails if the committed patch is out of date with the mangler.
tools/cr/plaster.py check
```

Commit the `rewrite/*.lit_mangler.ts` file together with the generated
`patches/*.patch`. A source may have at most one generator — you cannot have
both a `.yaml` plaster and a `.lit_mangler.ts` targeting the same file.

The `mangle` function extracts all templates from the `.html.ts` file and loads
them into an HTMLElement, so you can manipulate them using the DOM APIs.

The second argument to this function is optional but lets you select what
template you want to edit (in the case of multiple nested templates).

For example:

```ts
// this template literal from upstream:
html`<div class="container">
  ${this.children.map((c) => html`<li class="chrome-item">${c.text}</li>`)}
</div>`

// would have two templates
// 1. For the container
// 2. For the children, iterated over the array.

// in our mangler:
// We'll make the following changes with a Lit Mangler:
// 1. Add a `.brave` class to the `.container` element
// 2. Add an `id` attribute to the `li` elements
// 3. Wrap the child text in a span

import { mangle } from 'lit_mangler'

mangle(
  (e) => {
    const container = e.querySelector('.container')

    // Its good practise to throw an error when the mangler can't find something
    // - it will cause the build to fail, so we'll know quickly that something
    // went wrong.
    if (!container) throw new Error("Couldn't find the container")
    // Note: We use this predicate to select the right template.
  },
  (t) => t.text.includes('class="container"'),
)

mangle(
  (e) => {
    // Note: The element passed to the mangler is a document fragment, as there
    // could be multiple root elements in a template.
    const li = e.querySelector('li')

    // Assuming our children have an id element. Note: We set this to a string
    // literal, because we're editing the source text of the .html.ts file.
    li.setAttribute('id', '${c.id}')

    // Similarly, we need to escape the template interpolation here, because we
    // want it to happen at runtime, not now!
    // If we mess something up we'll get a typescript error (as the mangled source
    // file still runs through the type checker)!
    li.innerHTML = `<span>
    \${c.text}
  </span>`
    // select the list items
  },
  (t) => t.text.startsWith('<li'),
)
```

A template that holds a nested `html` template literal inside an _attribute
value_ can't be mangled at all — the quotes in the nested template terminate the
attribute as far as the parser is concerned, and round-tripping it silently
drops markup. Mangle one of its nested templates instead (only the templates you
actually mangle get re-serialized; the rest are carried through as text), and do
whatever is left from the companion `chromium_src` override. The generated patch
shows what the round-trip did, so check it whenever a mangle is added.

Two more things the DOM APIs can't express, because the mangler round-trips the
template through a real HTML parser:

- `setAttribute()` rejects Lit's `?attr` and `@event` names ('?' and '@' aren't
  valid in an attribute name), even though the parser accepts them in markup. To
  add one to an element that's already in the template, splice it into the
  element's `outerHTML` — which re-parses, and so invalidates your reference to
  that element.
- Attribute names are lowercased, so a `.camelCaseProperty` binding only
  survives if that exact spelling already appears somewhere in the file being
  mangled. Otherwise, render the element from a method on the component and
  interpolate that (`${this.renderThing_()}`) instead.

### Keeping manglers up to date

Because the mangler produces a committed patch, staleness is caught the same way
as for any plaster:

- `tools/cr/plaster.py check` (run in presubmit via `CheckPlasterFiles`) fails
  if the committed patch no longer matches what the mangler produces.
- `npm run update_patches` will not clobber a mangler-owned patch; it errors and
  tells you to run `tools/cr/plaster.py apply` if the patch is out of date.

If `check` fails after a Chromium bump, upstream has changed. Confirm the
override still makes sense, then run `tools/cr/plaster.py apply` to regenerate
the patch and commit the result.

### Behavioral note: manglers run on the raw upstream source

The mangler now transforms the **raw** upstream `.html.ts` (with its copyright
header present and grit directives such as `<if expr>` / `<include>`
unresolved), and the resulting patch is applied before grit preprocessing runs
at build time. This differs from the old build-time mangler, which ran on the
already-preprocessed output.

Two consequences to be aware of:

- Avoid mangling a template that contains a grit `<include>`. The transform
  round-trips the template through the DOM, which treats `<include>` as a
  container rather than a standalone directive: it appends a spurious
  `</include>` and swallows the markup that follows it. `<if expr>` regions are
  safe — they round-trip unchanged, and mangling inside one is fine (see
  `rewrite/chrome/browser/resources/history/synced_device_manager.html.ts.lit_mangler.ts`).
- The DOM round-trip reformats the whole template it touches, collapsing
  multi-line attribute lists onto a single line. The generated patch is
  therefore larger than the logical change and may need regenerating after
  upstream whitespace changes. This is expected — the patch is
  machine-generated, never hand-edited; just re-run `tools/cr/plaster.py apply`.

## Polymer Template Modifications

Polymer templates are just HTML Template elements, so you can easily modify them
with a `chromium_src` override (for the JS file) or more easily via the
`polymer_overriding` utils in `//brave/ui/webui/resources/polymer_overriding.ts`

## Adding New Files

Often, you won't only be changing upstream elements but will also need to add
new elements to the page to get things looking right.

In this scenario, its best to add a new build target to Brave and patch it into
the upstream build for that WebUI.

See `//brave/browser/resources/settings/BUILD.gn` and
`//brave/browser/resources/settings/settings.gni` for how to get this setup.

## Strings

When using translated strings you should follow the guidance in the
[webui strings explainer](./webui_strings_explainer.md) to reduce boilerplate
and ensure we catch misspelt strings.
