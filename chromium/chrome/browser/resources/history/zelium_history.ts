// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: what chrome://history does beyond Chromium's page.
 * The list counts the visits of a day for its header and knows which row its
 * menu is open for, and the toolbar opens "Delete browsing data". Importing
 * it also sets the page's variables (zelium_shared_vars.css).
 */

import 'chrome://resources/cr_components/managed_footnote/managed_footnote.js';
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';
import 'chrome://resources/cr_elements/icons.html.js';
import './zelium_shared_vars.css.js';

import {BrowserProxyImpl} from './browser_proxy.js';
import type {HistoryListElement} from './history_list.js';

/**
 * The number of visits in the day that starts at index `i`. It is 0 for a row
 * that starts no day, for search results, and for the last loaded day while
 * more history can load, since that count is not final.
 */
export function dayCount(this: HistoryListElement, i: number): number {
  const first = this.historyData_[i];
  if (!first || this.searchedTerm !== '' || !this.isCardStart_(first, i)) {
    return 0;
  }
  let end = i + 1;
  while (this.historyData_[end]?.dateRelativeDay === first.dateRelativeDay) {
    end++;
  }
  if (end === this.historyData_.length && !this.resultLoadingDisabled_) {
    return 0;
  }
  return end - i;
}

/**
 * Forgets the row the menu was opened from, so that the row hides its menu
 * button again. A close event that arrives after the menu opened for another
 * row changes nothing.
 */
export function onSharedMenuClose(this: HistoryListElement) {
  if (!this.$.sharedMenu.getIfExists()?.open) {
    this.actionMenuModel_ = null;
  }
}

/** Opens chrome://settings/clearBrowserData in a tab. */
export function openClearBrowsingData() {
  const browserProxy = BrowserProxyImpl.getInstance();
  browserProxy.recordAction('InitClearBrowsingData');
  browserProxy.handler.openClearBrowsingDataDialog();
}
