// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_TREE_TAB_TREE_RESTORE_H_
#define CHROME_BROWSER_UI_TABS_TREE_TAB_TREE_RESTORE_H_

#include "components/sessions/core/session_id.h"

class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace sessions::tab_restore {
struct Tab;
}  // namespace sessions::tab_restore

namespace zelium {

// A folded tab tree branch closes as a whole, one history entry per tab. Call
// this after `contents` was restored from `tab` into `model`, the strip of the
// window `context_id`: when the tab closed with a branch, the next entries of
// that branch come back in a posted task, at their places, and the branch's
// root becomes active. Does nothing for a tab restored with its group or
// window, which bring their tabs themselves.
void RestoreRestOfTabTreeBranch(SessionID context_id,
                                TabStripModel* model,
                                content::WebContents* contents,
                                const sessions::tab_restore::Tab& tab,
                                bool is_restoring_group_or_window);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_TREE_TAB_TREE_RESTORE_H_
