// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: the days of chrome://downloads. A day is one bordered
 * group, so the list tells each row whether it closes its day and how many
 * downloads the day holds.
 */

import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';
import 'chrome://resources/cr_elements/icons.html.js';

import type {DownloadsManagerElement} from './manager.js';

/**
 * How many downloads the browser sends at a time (DownloadsListTracker's
 * chunk size). A shorter batch at the end of the list is the last one.
 */
const CHUNK_SIZE = 20;

/**
 * The lists that have received their last download, which makes the count of
 * their last day final.
 */
const allLoaded: WeakSet<DownloadsManagerElement> = new WeakSet();

/**
 * Has to be called before `count` downloads are inserted at `index`, so that
 * a batch at the end of the list tells whether more can follow.
 */
export function noteInsert(
    this: DownloadsManagerElement, index: number, count: number) {
  if (index !== this.items_.length) {
    return;
  }
  if (count < CHUNK_SIZE) {
    allLoaded.add(this);
  } else {
    allLoaded.delete(this);
  }
  this.requestUpdate();
}

/** Whether the item at `index` is the last of its day. */
export function isDayEnd(this: DownloadsManagerElement, index: number):
    boolean {
  const next = this.items_[index + 1];
  return !next || !next.hideDate;
}

/**
 * The number of downloads in the day that starts at `index`. It is 0 for an
 * item that starts no day, and for the last day while more downloads can
 * load, since that count is not final.
 */
export function dayCount(this: DownloadsManagerElement, index: number):
    number {
  if (this.items_[index]?.hideDate !== false) {
    return 0;
  }
  let end = index + 1;
  while (this.items_[end]?.hideDate) {
    end++;
  }
  if (end === this.items_.length && !allLoaded.has(this)) {
    return 0;
  }
  return end - index;
}
