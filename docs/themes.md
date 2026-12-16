# Themes

Patch `theme`, and `zen_theme` in `chromium/chrome/browser/ui/color/zelium_color_mixer.cc`.

The colours of "Customize Chrome" (the side panel, the profile's page in settings) begin with two
of zelium's own, before Chromium's:

| Chip | What it is | Chromium's state | `UserColorSource` |
| --- | --- | --- | --- |
| Zelium | zelium's own theme: Zen's default theme over Helium's grey one ([`tab-rows.md`](tab-rows.md)) | grey, `kGrayscaleThemeEnabled` | `kGrayscale` |
| Helium | Helium's grey theme as it was, without anything of Zen's | the default colour, no colour of the user's | `kBaseline` |

The user asked for Helium's theme back on 2026-12-15 ("давай вернём в браузер дефолтную тему,
которая была в Helium ... добавить сюда старую тему рядышком ... на второе место"). Zen's theme had
replaced it for every profile without a colour of the user's, so it could not be had at all.

## Which state is which

Helium makes the grey theme the default: a new profile gets it, and so does every reset to the
default theme (`default-theme.patch`: `ThemeService::Init()` and `UseDefaultTheme()`, which the
"Reset to default" of "Customize Chrome" and "Use Classic" in settings call). An incognito window is
grey too (`ThemeService::GetColorProviderKey()`). So zelium's theme stays on the grey state: every
profile and every incognito window keeps Zen's theme as before, and nothing migrates.

Helium's theme takes the default colour, the chip Helium removed from the picker
(`default-theme.patch`) and the theme patch puts back second. Only that chip reaches it now; a
profile that was on it before took Zen's theme there and now has Helium's. Whatever resets the
theme leaves it for zelium's, as Helium's resets all set the grey state: the two above, and "Undo"
after an extension theme is installed (`ThemeService::BuildReinstallerForCurrentTheme()`).

Helium's `UseDefaultTheme()` also runs on every start: `ThemeService::InitFromPrefs()` loads a
profile on the default theme through `UseTheme(kDefault)`, before the service is ready. Helium's
grey switch there turned the baseline back into the grey state each time, so the Helium chip did
not survive a restart (the user, 2026-12-16: "не сохраняется после перезапуска"). The theme patch
returns from `UseDefaultTheme()` before that switch while the service is not ready; nothing else in
it acts then (`ClearThemeData()` and `NotifyThemeChanged()` return at once). A new profile still
gets the grey state from `ThemeService::Init()`, and every profile that Helium or zelium started
once before this has it saved. A profile brought over from Chromium on the default theme stays on
the baseline now, Helium's theme.

Chromium paints the baseline with its blue palette and the grey state with that palette under the
grey overrides of `AddGrayscaleSysColorOverrides()`. The theme patch applies those overrides to the
baseline as well, in `AddSysColorMixer()`, so the baseline is exactly what Helium paints in its grey
theme: the frame and the sidebar in neutral grey, Helium's blue for the accent. Other baselines
(isolated web apps, `omnibox_everywhere`) take the same grey. An extension theme is on the baseline
too (`ThemeService::GetIsBaseline()` only asks for no colour of the user's), and keeps the blue
palette under its own colours: the overrides skip a key with a `custom_theme`.

A desktop theme ("Use GTK", "Use Qt") has no colour either, and the picker would take it for the
default one and check the Helium chip. The handler tells it `is_system_theme`
(`theme_color_picker.mojom`, on the condition `ThemeService::GetColorProviderKey()` has for it), and
no chip is checked then.

## The chips

The two chips are `greyDefaultColor` (Zelium) and `defaultColor` (Helium) in
`theme_color_picker.html.ts`, with their names in place of the strings of Chromium's grey and default
colours, as names are not translated. Their swatches come from `color_utils.ts`: the frame on top,
the accent bottom left, the base bottom right.

| Swatch | Top | Accent | Base |
| --- | --- | --- | --- |
| Zelium, light | `#ebebeb`, Zen's surface | `#171717`, the primary colour of zelium's controls | `#c7c7c7` |
| Zelium, dark | `#1b1b1b` | `#e6e6e6` | `#757575` |
| Helium, light | `#e3e3e3` | `#3551d2`, Helium's blue | `#c7c7c7` |
| Helium, dark | `#474747` | `#bac3ff` | `#757575` |

Helium's swatches are those Helium gave its grey chip.

## DevTools

DevTools is told which palette to paint with (`GetUserColorSource()` in `devtools_ui_bindings.cc`):
`baseline-grayscale` for the grey state, `baseline-default`, Chromium's blue, for the baseline. The
theme patch tells it `baseline-grayscale` for the baseline as well, so it is grey in Helium's theme
as it was in Helium, unless a theme supplier (an extension theme, GTK, Qt) paints the browser.
`chrome://theme/colors.css` still writes `--user-color-source:baseline-default` for the baseline;
only DevTools reads that name, and it takes it from `GetUserColorSource()`.

## What every theme takes

`zen_theme` in `zelium_color_mixer.cc` holds Zen's and Sonora's colours: the surface, the URL bar,
the menus, the bubbles' card and hairline, the controls on it and the tooltips. The baseline, the
desktop themes, an extension theme and a colour of the user's keep Chromium's for all of these, so
Helium's theme stays Helium's. A colour that only gives one of zelium's own controls a meaning
stands outside that block and is made from the theme's own colours: the filled pin of a pinned
extension is the text's colour (`ui::kColorLabelForeground`) on every theme, as Chromium's Google
blue there marked the action its struck-out pin had (`docs/extensions-menu.md`).
