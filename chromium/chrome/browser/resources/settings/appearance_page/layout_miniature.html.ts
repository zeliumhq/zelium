// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsLayoutMiniatureElement} from './layout_miniature.js';

// Each layer of the picture draws the window in one palette, with the page as
// a plain card. With only the sidebar, the sidebar holds the address pill,
// three Essentials and the tabs. With the top toolbar, a bar across the top
// holds the address pill and the sidebar below it the Essentials and the
// tabs. The system title bar is a band above all that. A picture of tab rows
// draws only tabs.
export function getHtml(this: SettingsLayoutMiniatureElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.layerSchemes_().map(scheme => html`
  <div class="layer" scheme="${scheme}">
    <div class="win" layout="${this.shownLayout_()}"
        rows="${this.rows || nothing}"
        ?right="${!!this.rightAlignedPref_?.value}"
        ?rounded="${!!this.roundedFramePref_?.value}"
        ?raised="${!!this.tabDepthPref_?.value}"
        ?float-side="${this.isSideFloating_()}"
        ?float-top="${this.isTopHidden_()}"
        ?titlebar="${this.hasSystemTitleBar_()}">
      <div class="page"></div>
      <div class="bar"><span class="field"></span></div>
      <div class="side">
        <span class="field"></span>
        <span class="essentials"><i></i><i></i><i></i></span>
        <span class="tabs">
          ${Array.from({length: this.tabCount_()}, (_, index) => html`
            <i ?active="${index === 1}"></i>
          `)}
        </span>
      </div>
    </div>
  </div>
`)}
<!--_html_template_end_-->`;
  // clang-format on
}
