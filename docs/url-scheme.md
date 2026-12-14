# The address scheme

Patch `branding` (the `url-scheme` patch until 2026-12-14).

The browser's own pages show as `zelium://settings`, `zelium://history` and so on, where Helium
shows `helium://`. The user asked for it on 2026-12-12.

Helium's `override-chrome-protocol.patch` adds the scheme as `content::kHeliumUIScheme`: it
registers it as a WebUI scheme, writes it in place of `chrome://` wherever a URL is shown or copied,
and turns it back into `chrome://` before a navigation. The pages themselves still load from
`chrome://`. zelium changes only the value, so every one of those places follows. The constant
keeps Helium's name, which leaves Helium's lines that use it alone.

The scheme's name is also written out in three places that don't use the constant: the copy in
`components/url_formatter/url_fixer.cc` (it can't depend on `//content`), the suggestions of
`BuiltinProvider` as the scheme is typed, and the prefix of internal tabs in Tab Search.

`helium://` is no longer a scheme the browser knows, so a typed `helium://settings` becomes a
search. A bookmark of one of these pages holds its `chrome://` address and still opens, and
history doesn't record them.

The address bar's shortcuts do record them. `ShortcutsBackend` keeps every suggestion the user
picked, with the address it opened and the text it showed, so a profile that ran with
`helium://` went on suggesting `helium://settings/` for "set", and picking it searched for that
text. When the shortcuts load, `InitInternal()` moves each such row to `zelium://`, its address,
its `fill_into_edit` and its `contents`, and writes it back. Both schemes have six letters, so the
stored highlight offsets of `contents` still fit, which a `static_assert` holds to.

## Rebuilds

`content/public/common/url_constants.h` is a dependency of 823 objects of the development build
(`siso query deps`), so the change recompiles those once.
