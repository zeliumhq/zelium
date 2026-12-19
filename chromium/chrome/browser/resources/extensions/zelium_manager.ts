// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: on chrome://extensions a click leaves no focus ring
 * on what the page focuses after it. Importing this file is enough.
 */

import {trackPointerFocus} from 'chrome://resources/cr_elements/zelium_pointer_focus.js';

trackPointerFocus();
