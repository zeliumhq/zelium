// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {RestartType} from '../relaunch_mixin_lit.js';

import type {SettingsZeliumBrowserLanguageElement} from './zelium_browser_language.js';

export function getHtml(this: SettingsZeliumBrowserLanguageElement) {
  return html`<!--_html_template_start_-->
<div class="cr-row first">
  <div class="flex cr-padded-text">
    <div id="label">$i18n{zeliumBrowserLanguage}</div>
    <div class="secondary">${this.getDescription_()}</div>
  </div>
  ${this.isRestartNeeded_() ? html`
    <cr-button id="restart" class="action-button"
        @click="${this.onRestartClick_}">
      $i18n{restart}
    </cr-button>
  ` : ''}
  <select id="select" class="md-select" aria-labelledby="label"
      ?disabled="${this.isDisabled_()}" @change="${this.onLanguageChange_}">
    ${this.state_ ? html`
      <option value="">${this.getSystemLabel_()}</option>
      <hr>
      ${this.getLanguages_().map(item => html`
        <option value="${item.code}">${this.getLanguageLabel_(item)}</option>
      `)}
    ` : ''}
  </select>
</div>
${this.shouldShowRelaunchDialog ? html`
  <relaunch-confirmation-dialog .restartType="${RestartType.RESTART}"
      @close="${this.onRelaunchDialogClose}">
  </relaunch-confirmation-dialog>
` : ''}
<!--_html_template_end_-->`;
}
