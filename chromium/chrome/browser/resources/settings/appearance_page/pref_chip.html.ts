// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsPrefChipElement} from './pref_chip.js';

export function getHtml(this: SettingsPrefChipElement) {
  return html`<!--_html_template_start_-->
<button id="chip" type="button" aria-pressed="${this.isChecked_()}"
    aria-label="${this.name || nothing}"
    aria-description="${this.description || nothing}"
    ?disabled="${this.isDisabled_()}" @click="${this.onClick_}"
    @pointerenter="${this.onChipPointerenter_}"
    @pointerleave="${this.onChipPointerleave_}"
    @pointerdown="${this.onChipPointerdown_}" @focus="${this.onChipFocus_}"
    @blur="${this.onChipBlur_}" @keydown="${this.onChipKeydown_}">
  ${this.getIconPath_() ? html`
    <svg viewBox="0 0 24 24" aria-hidden="true">
      <path d="${this.getIconPath_()}"></path>
    </svg>
  ` : ''}
  <span id="label">${this.label}</span>
</button>
${this.getTooltip_() ? html`
  <cr-tooltip for="chip" manual-mode position="bottom" offset="8"
      animation-delay="350" fit-to-visible-bounds aria-hidden="true">
    ${this.getTooltip_()}
  </cr-tooltip>
` : ''}
<!--_html_template_end_-->`;
}
