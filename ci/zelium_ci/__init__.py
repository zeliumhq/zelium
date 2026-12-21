"""The CI code that zelium's platform builds share, in Python's standard library alone.

zelium-linux, zelium-windows and zelium-macos check out zelium and run these modules from it, on
Linux, Windows and macOS alike (Python 3.10 or newer, no other packages):

    gha        GitHub Actions: step outputs, the step summary, masks, annotations, and the
               environment for a process that runs untrusted code
    retry      one retry loop with backoff, for network operations
    attest     gh attestation verify, with a verdict of verified, rejected or unchecked
    artifact   SHA-256 digests of files and sets of files that jobs hand each other, and
               deleting a run's artifacts
    slots      the names of the remote cache's slots
    siso       siso's flags for the remote cache
    proxy      building and running reapi-trust-proxy, the remote cache's local proxy
    cache      the remote cache around a build: what it loads, and what it may publish
    thinlto    the linker's ThinLTO cache from one build to the next: pack, check, restore,
               compare, and when to check and publish it
    warm       the remote cache's warm-up for a new Helium: zelium applied file by file, and
               one shard's share of the compiles
    gn_args    merging GN args files
    smoke      the smoke test of a packaged browser
    release    a release's tag and anchor, the verification of its packages, publishing, notes
    chain      the build-chain workflow of a platform, written out
    platforms  what differs between the platforms, as data

Run one from a checkout with `python3 ci/zelium_ci <command> ...` or, with ci/ on PYTHONPATH,
`python3 -m zelium_ci <command> ...`; see ci/README.md.
"""

__version__ = '1'

__all__ = ['gha', 'retry', 'attest', 'artifact', 'slots', 'siso', 'proxy', 'cache', 'thinlto',
           'warm', 'gn_args', 'smoke', 'release', 'chain', 'platforms']
