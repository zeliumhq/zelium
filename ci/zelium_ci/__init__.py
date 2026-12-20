"""The CI code that zelium's platform builds share, in Python's standard library alone.

zelium-linux and zelium-windows check out zelium and run these modules from it, on Linux and on
Windows alike (Python 3.10 or newer, no other packages):

    gha        GitHub Actions: step outputs, the step summary, masks, annotations, and the
               environment for a process that runs untrusted code
    retry      one retry loop with backoff, for network operations
    attest     gh attestation verify, with a verdict of verified, rejected or unchecked
    slots      the names of the remote cache's slots
    siso       siso's flags for the remote cache
    proxy      building and running reapi-trust-proxy, the remote cache's local proxy
    cache      the remote cache around a build: what it loads, and what it may publish
    artifact   SHA-256 digests of files and sets of files that jobs hand each other
    gn_args    merging GN args files
    smoke      the smoke test of a packaged browser
    platforms  what differs between the platforms, as data

Run one from a checkout with `python3 ci/zelium_ci <command> ...` or, with ci/ on PYTHONPATH,
`python3 -m zelium_ci <command> ...`; see ci/README.md.
"""

__version__ = '1'
