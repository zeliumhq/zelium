# Extension storage during startup

uBlock Origin holds requests while it loads its filters. A restored tab opened
during this interval can spend seconds waiting for the extension to finish
reading settings. Deferring quota accounting reduces storage work without changing
request filtering or the point at which the extension releases requests.

## Deferred quota accounting

`SettingsStorageQuotaEnforcer` normally reads every value and serializes
it again to calculate the size of the database on the first write.
An extension with `unlimitedStorage` writes to `chrome.storage.local` with
`IGNORE_QUOTA`. uBlock Origin makes a small write during startup. In a
profile with the default filter lists, this could read and parse 38 MB.

With `extension-storage-quota`, a write with `IGNORE_QUOTA` goes straight to
the backing store if usage has never been counted. A later `getBytesInUse()`
or quota check still counts all stored values, including earlier writes.
Subsequent writes keep the count up to date. The full read could also
discover damaged entries. With deferred accounting, the first operation
to discover invalid JSON can be a write or deletion that reads the old
value to generate change notifications. The backing store can delete
the damaged entry and report corruption instead of committing that batch.
The caller then needs to retry. Unrelated entries may remain unchecked
until the next full count or a read of their own key.

## Tests

- `ExtensionSettingsQuotaTest.IgnoringQuotaDoesNotReadTheDatabase` and
  `QuotaCountsWritesThatIgnoredIt` in `extensions_unittests` exercise deferred
  accounting, deletion, a later usage query and subsequent quota enforcement.

## Restoring a tab on Linux

On 2026-12-27 a component build on a virtual X11 display restored 12 tabs
from a copy of the same profile at each launch. The profile used default
filter lists and had a saved filter snapshot in two level-0 tables. A tab
was selected about 3.6 seconds after launch. The table gives medians and
ranges for five interleaved launches of each configuration.

| Metric | Original | Deferred quota |
| --- | --- | --- |
| Extension storage CPU time | 2478 ms (2253–2659) | 1418 ms (1405–1545) |
| Time from extension page startup to readiness | 3.3 s (2.9–4.2) | 2.4 s (1.7–3.8) |
| Click to request reaching the local server | 2.5 s (0.1–3.0) | 1.6 s (0.8–3.3) |

In the fastest original run the click preceded listener registration.
