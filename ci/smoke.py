#!/usr/bin/env python3
"""Smoke test of a packaged zelium; see zelium_ci/smoke.py.

    python3 ci/smoke.py --browser PATH --helium-version VERSION --chromium-version VERSION ...
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from zelium_ci.smoke import main  # noqa: E402  pylint: disable=wrong-import-position

if __name__ == '__main__':
    sys.exit(main())
