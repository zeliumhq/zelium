// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: the parts of chrome://history that Chromium's
 * templates do not have. Each function renders one of them in the place
 * where history_item.html.ts or history_toolbar.html.ts calls it.
 */

import {loadTimeData} from '//resources/js/load_time_data.js';
import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {HistoryItemElement} from './history_item.js';
import {openClearBrowsingData} from './zelium_history.js';

/**
 * The title of a day's header: the relative day ("Today"), then the date in
 * muted text. The card's title is split at its first " - ". A title without a
 * relative day, or a search title, stays whole.
 */
export function getDayTitleHtml(this: HistoryItemElement) {
  const title = this.cardTitle_();
  const at = this.searchTerm ? -1 : title.indexOf(' - ');
  const day = at < 0 ? title : title.slice(0, at);
  const date = at < 0 ? '' : title.slice(at + 3);
  return html`${day}<span id="day-date">${date}</span>`;
}

/** The number of visits in the day, at the far end of its header. */
export function getDayCountHtml(this: HistoryItemElement) {
  // clang-format off
  return html`
    <span id="day-count" aria-hidden="true" ?hidden="${!this.dayCount}">
      ${this.dayCount.toLocaleString()}
    </span>`;
  // clang-format on
}

/**
 * The toolbar's ghost button that opens "Delete browsing data", as the
 * sidebar's link does.
 */
export function getClearBrowsingDataHtml() {
  // clang-format off
  return html`
  <cr-button id="clearBrowsingData"
      title="${loadTimeData.getString('clearBrowsingDataLinkTooltip')}"
      ?disabled="${loadTimeData.getBoolean('isGuestSession')}"
      @click="${openClearBrowsingData}">
    ${loadTimeData.getString('clearBrowsingData')}
  </cr-button>`;
  // clang-format on
}
