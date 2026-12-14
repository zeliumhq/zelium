// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsMiniatureCardsElement} from './miniature_cards.js';

export function getHtml(this: SettingsMiniatureCardsElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div id="group" role="radiogroup" aria-label="${this.label}"
    @keydown="${this.onKeydown_}">
  ${this.cards.map((card, index) => html`
    <div class="card" ?selected="${card.value === this.selected}">
      <button class="pick" type="button" role="radio"
          data-value="${card.value}"
          aria-checked="${card.value === this.selected}"
          aria-labelledby="name${index}"
          aria-description="${card.description || nothing}"
          tabindex="${this.isTabStop_(card, index) ? 0 : -1}"
          ?disabled="${this.disabled}" @click="${this.onPickClick_}">
      </button>
      <div class="frame">
        <settings-layout-miniature layout="${card.layout || ''}"
            scheme="${card.scheme || ''}" rows="${card.rows || nothing}">
        </settings-layout-miniature>
      </div>
      <div class="name" id="name${index}">${card.name}</div>
    </div>
  `)}
</div>
<!--_html_template_end_-->`;
  // clang-format on
}
