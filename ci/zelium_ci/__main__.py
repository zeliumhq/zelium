"""python3 -m zelium_ci COMMAND [ARGS...], or python3 ci/zelium_ci COMMAND [ARGS...]"""

import sys

if __package__ in (None, ''):
    # Run as `python3 ci/zelium_ci`: sys.path[0] is this directory, and the package is in ci/.
    import os

    sys.path[0] = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    from zelium_ci.cli import main  # pylint: disable=import-self
else:
    from .cli import main

if __name__ == '__main__':
    sys.exit(main())
