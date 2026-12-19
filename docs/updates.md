# Updates

Patch `update-toggle`.

zelium doesn't update itself. On Linux a new version comes as a new package
(zeliumhq/zelium-linux), and on Windows as a new installer: helium-windows' WinSparkle updater
would offer Helium's updates, so zelium-windows never turns it on (`UPDATER_ENV` in its
`zelium_windows/gn_args.py`). The development build is replaced by a new package of it
([dev-build.md](dev-build.md)).

## The toggle

Helium services have a toggle `helium.services.browser_updates`, in Settings and on the
onboarding's services step. Whatever it is called, it also turns component updates on and off
on every platform (`ShouldAccessComponentUpdateService()` in
`components/helium_services/helium_services_helpers.cc`): Widevine, the certificate revocation
list and the other parts Chromium updates apart from the browser. So it stays.

Helium words it by platform. On Linux it is "Allow automatic component updates", with a note that
the distribution's package manager updates the browser. Elsewhere it is "Allow automatic browser
updates" and promises browser updates, which zelium on Windows doesn't have. The patch gives
Windows the Linux title and a description that says what happens: components update by
themselves, and zelium itself is updated by installing its new version. Both strings change in
`chrome/app/settings_strings.grdp` and in the onboarding's
`components/helium_onboarding/helium_onboarding_strings.grdp`. Linux keeps Helium's wording.

## Translations

The titles take Helium's translations of the Linux title, whose English they now are. The
descriptions are Helium's first two sentences of the Linux one, with zelium's third, in
`i18n/zelium` ([translations.md](translations.md)).
