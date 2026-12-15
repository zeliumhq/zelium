// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview The template of 'settings-menu' in zelium, in place of
 * Chromium's settings_menu.html.ts: the sidebar in named areas, one item for
 * each tab (zelium_tabs.ts), with Extensions and About at its foot.
 */

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getZeliumAreas, onZeliumMenuMouseover} from '../zelium_tabs.js';

import type {SettingsMenuElement} from './settings_menu.js';

export function getHtml(this: SettingsMenuElement) {
  return html`<!--_html_template_start_-->
<div role="navigation">
  <cr-menu-selector id="menu" selectable="a:not(#extensionsLink)"
      attr-for-selected="href" @iron-activate="${this.onIronActivate_}"
      @click="${this.onLinkClick_}" @mouseover="${onZeliumMenuMouseover}"
      selected-attribute="selected">
    ${getZeliumAreas().map(area => html`
      <div class="area-name" role="presentation">${area.title}</div>
      ${area.tabs.map(tab => html`
        <a role="menuitem" id="${tab.pages[0].path.slice(1)}"
            href="${tab.pages[0].path}" class="cr-nav-menu-item">
          <cr-icon icon="${tab.icon}"></cr-icon>
          <span class="menu-label">${tab.title}</span>
        </a>
      `)}
    `)}
    <div class="menu-spacer" role="presentation"></div>
    <a role="menuitem" id="extensionsLink" class="cr-nav-menu-item"
        href="chrome://extensions" target="_blank"
        ?hidden="${this.shouldHideMenuItem_(this.pageVisibility_?.extensions)}"
        @click="${this.onExtensionsLinkClick_}"
        title="$i18n{extensionsLinkTooltip}">
      <cr-icon icon="zl:puzzle"></cr-icon>
      <span class="menu-label">$i18n{extensionsPageTitle}</span>
      <cr-icon class="external" icon="zl:external-link"></cr-icon>
    </a>
    <a role="menuitem" id="about-menu" href="/help" class="cr-nav-menu-item">
      <cr-icon icon="zl:info"></cr-icon>
      <span class="menu-label">$i18n{aboutPageTitle}</span>
    </a>
  </cr-menu-selector>
</div>
<!--_html_template_end_-->`;
}
