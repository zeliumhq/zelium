// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: the parts of a download's row that Chromium's
 * template (item.html.ts) does not have. Each function renders one of them
 * in the place where that template calls it.
 */

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {DownloadsItemElement} from './item.js';
import {fileExtension, isInterrupted, metaLine, pauseOrResumeIcon} from './zelium_item.js';

/** The day's name and the number of downloads in it, inside #date. */
export function getDateHtml(this: DownloadsItemElement) {
  // clang-format off
  return html`
  <span id="date-name" role="heading" aria-level="2">${
      this.computeDate_()}</span>
  <span id="date-count" aria-hidden="true" ?hidden="${!this.dayCount}">
    ${this.dayCount.toLocaleString()}
  </span>`;
  // clang-format on
}

/** The extension's tag on the file's tile. */
export function getExtensionHtml(this: DownloadsItemElement) {
  const extension = fileExtension(this.data);
  return html`
      <span id="extension" ?hidden="${!extension}">${extension}</span>`;
}

/** The muted line under the file name. */
export function getMetaHtml(this: DownloadsItemElement) {
  const meta = metaLine(this.data, this.computeTag_());
  // clang-format off
  return html`
      <div id="meta" role="gridcell"
          description-color="${this.iconAndDescriptionColor_()}"
          ?failed="${isInterrupted(this.data)}"
          ?hidden="${!meta}">${meta}</div>`;
  // clang-format on
}

/**
 * The quick buttons in front of the copy link button: retry, pause or resume,
 * and show in folder.
 */
export function getLeadingButtonsHtml(this: DownloadsItemElement) {
  // clang-format off
  return html`
        <cr-button id="quick-retry" ?hidden="${!this.data?.retry}"
            @click="${this.onRetryClick_}" focus-row-control
            focus-type="retry">
          <cr-icon icon="zl:rotate-cw" slot="prefix-icon"></cr-icon>
          ${this.i18n('controlRetry')}
        </cr-button>
        <cr-icon-button id="quick-pause-or-resume"
            iron-icon="${pauseOrResumeIcon(this.data)}"
            ?hidden="${!this.pauseOrResumeText_}"
            title="${this.pauseOrResumeText_}"
            aria-label="${this.pauseOrResumeText_}"
            @click="${this.onPauseOrResumeClick_}" focus-row-control
            focus-type="pauseOrResume">
        </cr-icon-button>
        <cr-icon-button id="quick-show-in-folder" iron-icon="zl:folder"
            ?hidden="${!this.computeShowQuickShow_()}"
            title="${this.data?.showInFolderText || ''}"
            aria-label="${this.data?.showInFolderText || ''}"
            @click="${this.onShowClick_}" focus-row-control
            focus-type="quickShow">
        </cr-icon-button>`;
  // clang-format on
}

/** The quick button that cancels a running download. */
export function getCancelHtml(this: DownloadsItemElement) {
  // clang-format off
  return html`
        <cr-icon-button id="quick-cancel" class="destructive" iron-icon="zl:x"
            ?hidden="${!this.showCancel_}"
            title="${this.i18n('controlCancel')}"
            aria-label="${this.i18n('controlCancel')}"
            @click="${this.onCancelClick_}" focus-row-control
            focus-type="cancel">
        </cr-icon-button>`;
  // clang-format on
}
