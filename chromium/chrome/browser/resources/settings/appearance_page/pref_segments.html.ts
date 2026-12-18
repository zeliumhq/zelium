// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsPrefSegmentsElement} from './pref_segments.js';

export function getHtml(this: SettingsPrefSegmentsElement) {
  return html`<!--_html_template_start_-->
<div class="group" role="radiogroup" aria-label="${this.label}">
  ${this.options.map((option, index) => html`
    <label>
      <input type="radio" name="choice" ?disabled="${this.isDisabled_()}"
          .checked="${this.isSelected_(option.value)}"
          data-index="${index}" @change="${this.onChange_}">
      <span>${option.name}</span>
    </label>
  `)}
</div>
<!--_html_template_end_-->`;
}
