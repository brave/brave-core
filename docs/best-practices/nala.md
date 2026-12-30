# Nala / Leo Design System Best Practices

For tokens, components, icons, and Storybook references, see the Nala / Leo
[AGENTS.md](https://github.com/brave/leo/blob/main/AGENTS.md) (also available
locally at `node_modules/@brave/nala/AGENTS.md`).

<a id="NA-001"></a> <a id="NA-003"></a> <a id="NA-004"></a>

## ❌ Don't Add Custom Icons — Use Leo/Nala Icons

**Always use the Leo/Nala icon system instead of adding new icon files.** Leo is
the canonical icon source across all platforms. Bypassing it leads to
inconsistency, duplicates, and maintenance burden.

> **Reviewer note:** Tag `@brave/nala-token-reviewers` when flagging this
> violation.

<a id="NA-009"></a>

### Android

Add icons to `android/nala/icons.gni` instead of creating new drawable
resources.

```gn
# ❌ WRONG - adding a new drawable file directly
# android/java/res/drawable/ic_my_new_icon.xml  ← don't do this

# ✅ CORRECT - add the icon entry to the Nala icons list
# android/nala/icons.gni
nala_icons = [
  ...
  "ic_my_new_icon.xml",
  ...
]
```

<a id="NA-010"></a>

### WebUI

Add the icon name to the `leo_icons` array in `ui/webui/resources/BUILD.gn`
instead of adding a new `.svg` file.

```html
<!-- ❌ WRONG - raw SVG file added to the WebUI directory -->
<img src="my_icon.svg" />

<!-- ✅ CORRECT - Leo icon component (icon added to leo_icons in ui/webui/resources/BUILD.gn) -->
<leo-icon name="my-icon-name"></leo-icon>
```

<a id="NA-011"></a>

### C++ browser UI

Add to the `leo_icons` array in `components/vector_icons/BUILD.gn` instead of
creating a new `.icon` file.

```gn
# ❌ WRONG - new standalone vector icon file
# components/vector_icons/my_new_icon.icon

# ✅ CORRECT - add to the leo_icons list in components/vector_icons/BUILD.gn
leo_icons = [
  ...
  "my-icon-name",
  ...
]
```

---

<a id="NA-002"></a>

## ❌ Don't Add New Android Color Tokens — Use Existing Nala Color Tokens

**When adding color values on Android, use existing Nala/Leo color tokens
instead of defining new color resources.** New color definitions in
`res/values/colors.xml` or similar files bypass the design system and create
inconsistency across themes and platforms.

> **Reviewer note:** Tag `@brave/nala-token-reviewers` when flagging this
> violation.

```xml
<!-- ❌ WRONG - defining a new color resource -->
<!-- res/values/colors.xml -->
<color name="my_custom_blue">#1A73E8</color>

<!-- ✅ CORRECT - use an existing Nala/Leo color token -->
<color name="...">@color/leo_color_button_background</color>
```

---

<a id="NA-005"></a> <a id="NA-006"></a>

## ❌ Don't Use HTML Elements or Custom Components When Leo Provides Them

**In WebUI React code, use Leo components from `@brave/nala/react/*` instead of
native HTML elements or custom re-implementations.** Leo components are
design-system-approved, theme-aware, and accessible. Using raw HTML or
hand-rolling equivalents produces visual inconsistency, bypasses Brave's design
tokens, and requires manual accessibility work.

> **Reviewer note:** Tag `@brave/nala-token-reviewers` when flagging this
> violation.

<a id="NA-007"></a>

### Use Leo instead of native HTML elements

| Instead of…               | Use…                                               |
| ------------------------- | -------------------------------------------------- |
| `<select>`                | `Dropdown` from `@brave/nala/react/dropdown`       |
| `<button>`                | `Button` from `@brave/nala/react/button`           |
| `<input type="text">`     | `Input` from `@brave/nala/react/input`             |
| `<input type="checkbox">` | `Checkbox` from `@brave/nala/react/checkbox`       |
| `<input type="radio">`    | `RadioButton` from `@brave/nala/react/radioButton` |
| Toggle/switch UI          | `Toggle` from `@brave/nala/react/toggle`           |
| `<dialog>` / modal        | `Dialog` from `@brave/nala/react/dialog`           |

```tsx
// ❌ WRONG - native HTML select
;<select
  value={value}
  onChange={(e) => setValue(e.target.value)}
>
  <option value='a'>Option A</option>
  <option value='b'>Option B</option>
</select>

// ✅ CORRECT - Leo Dropdown
import Dropdown from '@brave/nala/react/dropdown'
;<Dropdown
  value={value}
  onChange={(e) => setValue(e.detail.value)}
>
  <leo-option value='a'>Option A</leo-option>
  <leo-option value='b'>Option B</leo-option>
</Dropdown>
```

```tsx
// ❌ WRONG - native HTML button
;<button
  onClick={handleClick}
  disabled={isLoading}
>
  Submit
</button>

// ✅ CORRECT - Leo Button
import Button from '@brave/nala/react/button'
;<Button
  onClick={handleClick}
  isDisabled={isLoading}
>
  Submit
</Button>
```

```tsx
// ❌ WRONG - native HTML input
;<input
  type='text'
  value={value}
  onChange={(e) => setValue(e.target.value)}
/>

// ✅ CORRECT - Leo Input
import Input from '@brave/nala/react/input'
;<Input
  value={value}
  onInput={(e) => setValue(e.detail.value)}
/>
```

<a id="NA-008"></a>

### Don't reinvent components that Leo already provides

Before creating a custom React component, check whether Leo already provides it.
Custom re-implementations add maintenance burden and are often less accessible
than the Leo originals.

| Don't build a custom…                | Use…                                                                                                                             |
| ------------------------------------ | -------------------------------------------------------------------------------------------------------------------------------- |
| Button with a dropdown menu          | `ButtonMenu` from `@brave/nala/react/buttonMenu`                                                                                 |
| Tooltip / hover popover              | `Tooltip` from `@brave/nala/react/tooltip`                                                                                       |
| Segmented control / tab switcher     | `SegmentedControl` + `SegmentedControlItem` from `@brave/nala/react/segmentedControl` / `@brave/nala/react/segmentedControlItem` |
| Loading spinner / activity indicator | `ProgressRing` from `@brave/nala/react/progressRing`                                                                             |
| Dropdown/context menu                | `Menu` from `@brave/nala/react/menu`                                                                                             |
| Modal / overlay dialog               | `Dialog` from `@brave/nala/react/dialog`                                                                                         |
| Toast / notification banner          | `Alert` from `@brave/nala/react/alert`                                                                                           |
| Collapsible / accordion              | `Collapse` from `@brave/nala/react/collapse`                                                                                     |

```tsx
// ❌ WRONG - hand-rolled loading spinner
function Spinner() {
  return (
    <div
      className='spinner'
      aria-label='Loading...'
    />
  )
}

// ✅ CORRECT - Leo ProgressRing
import ProgressRing from '@brave/nala/react/progressRing'
;<ProgressRing />
```

```tsx
// ❌ WRONG - custom tooltip built from a div + hover state
function MyTooltip({ text, children }) {
  const [visible, setVisible] = React.useState(false)
  return (
    <div
      onMouseEnter={() => setVisible(true)}
      onMouseLeave={() => setVisible(false)}
    >
      {children}
      {visible && <div className='tooltip'>{text}</div>}
    </div>
  )
}

// ✅ CORRECT - Leo Tooltip
import Tooltip from '@brave/nala/react/tooltip'
;<Tooltip text='Helpful hint'>
  <Button>Hover me</Button>
</Tooltip>
```

```tsx
// ❌ WRONG - bespoke segmented control
function MySegmentedControl({ options, value, onChange }) {
  return (
    <div className='segmented-control'>
      {options.map((opt) => (
        <button
          key={opt.value}
          className={value === opt.value ? 'active' : ''}
          onClick={() => onChange(opt.value)}
        >
          {opt.label}
        </button>
      ))}
    </div>
  )
}

// ✅ CORRECT - Leo SegmentedControl
import SegmentedControl from '@brave/nala/react/segmentedControl'
import SegmentedControlItem from '@brave/nala/react/segmentedControlItem'
;<SegmentedControl
  value={value}
  onChange={(e) => onChange(e.detail.value)}
>
  <SegmentedControlItem value='a'>Option A</SegmentedControlItem>
  <SegmentedControlItem value='b'>Option B</SegmentedControlItem>
</SegmentedControl>
```

---

<a id="NA-012"></a>

## ❌ Don't Create Intermediate Color Tokens — Use Nala Tokens Directly

**When referencing Nala/Leo color tokens in C++ color mixers, use the Nala token
directly at the call site instead of creating an intermediate `kColor*` token
that just maps to it.** Extra indirection obscures the actual token being used
and adds maintenance burden when the design system changes.

```cpp
// ❌ WRONG - unnecessary intermediate token
// In brave_color_id.h:
BRAVE_COLOR_ID(kColorSidebarPanelBackground)

// In brave_color_mixer.cc:
mixer[kColorSidebarPanelBackground] = {nala::kColorContainerBackground};

// In side_panel_view.cc:
SetBackground(views::CreateThemedSolidBackground(kColorSidebarPanelBackground));

// ✅ CORRECT - use the Nala token directly
// In side_panel_view.cc:
SetBackground(views::CreateThemedSolidBackground(nala::kColorContainerBackground));
```

---

<a id="NA-013"></a>

## ❌ Don't Work Around `@brave/nala` npm Problems — File an Issue on brave/leo

**NEVER work around a problem with the `@brave/nala` npm package in brave-core.
Post an issue on [brave/leo](https://github.com/brave/leo/issues) that describes
the problem instead.** This covers any Leo defect: wrong or surprising component
behavior and timing, bad types, and packaging. Local workarounds hide the bug
from the Leo team, make brave-core diverge from the design system, and leave
every other Leo consumer to hit the same problem.

When the cause is a Leo defect, you MUST NOT patch or edit `node_modules`, copy
or re-implement a Leo component or style locally, suppress Leo type errors with
`@ts-ignore`, `@ts-expect-error`, or `any` casts, or add application-side
compensation (refs, stable-callback wrappers, extra effects, delays, retries).
Adding a tracking `TODO` does not make a Leo workaround acceptable; the fix
belongs in Leo.

Ordinary refs, `useCallback`, and local components that do not compensate for a
Leo defect are fine. Flag them only when the code or PR description ties them to
a Leo problem.

```tsx
// ❌ WRONG - silencing a Leo problem locally
// @ts-ignore Leo's types reject this usage
<Dropdown onChange={(e: any) => onChange(e.detail.value)} />

// ❌ WRONG - ref indirection added to compensate for Leo's component behavior
const sendRef = React.useRef<() => void>(() => {})
const onSendClick = React.useCallback(() => sendRef.current(), [])
sendRef.current = () => props.onSend(amount)
<Button onClick={onSendClick}>Send</Button>
```

```bash
# ✅ CORRECT - report it on brave/leo and leave the brave-core code alone
gh issue create --repo brave/leo \
  --title "<component>: <short description of the problem>" \
  --body "<steps to reproduce, @brave/nala version, expected vs. actual>"
```

Include the `@brave/nala` version, the affected component or import path, steps
to reproduce, and expected vs. actual behavior so the Leo team can act on the
issue without follow-up questions.

---
