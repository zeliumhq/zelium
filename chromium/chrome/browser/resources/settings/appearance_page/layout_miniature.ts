// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview 'settings-layout-miniature' is a picture of the browser
 * window in a layout, drawn from the design tokens in the language of
 * design/layout-settings.html: the window's surface holds the sidebar and
 * the toolbar, and the page is a plain card inset in it. The sidebar is an
 * address pill, three Essentials and a few tab pills, with nothing finer.
 * It follows the side of the sidebar, compact mode, where the hidden
 * sidebar floats as a card and the bar on top may hide too, the rounded
 * frame and raised tabs. With
 * `rows` set it draws a nearer view of the sidebar's tabs in one of the tab
 * row styles instead. It is a picture only, hidden from screen readers.
 */

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './layout_miniature.css.js';
import {getHtml} from './layout_miniature.html.js';

type PrefObject<T> = chrome.settingsPrivate.PrefObject<T>;

const SettingsLayoutMiniatureElementBase =
    PrefServiceObserverMixinLit(CrLitElement);

export class SettingsLayoutMiniatureElement extends
    SettingsLayoutMiniatureElementBase {
  static get is() {
    return 'settings-layout-miniature';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      layout: {type: String},
      scheme: {type: String},
      rows: {type: String},

      toolbarOnTopPref_: {type: Object},
      rightAlignedPref_: {type: Object},
      sidebarHiddenPref_: {type: Object},
      hideTopBarPref_: {type: Object},
      roundedFramePref_: {type: Object},
      tabDepthPref_: {type: Object},
      customFramePref_: {type: Object},
    };
  }

  /**
   * The layout to draw: 'sidebar' for the toolbar in the sidebar, 'top' for
   * the bar across the top. Empty draws the layout in use.
   */
  accessor layout: string = '';

  /**
   * The palette to draw in: 'light', 'dark', or 'device' for half of each.
   * Empty draws in the page's own.
   */
  accessor scheme: string = '';

  /**
   * The tab row style to draw the sidebar's tabs in, 'comfortable' or
   * 'compact'. Empty draws the window in its layout.
   */
  accessor rows: string = '';

  private accessor toolbarOnTopPref_: PrefObject<boolean>|undefined = undefined;
  protected accessor rightAlignedPref_: PrefObject<boolean>|undefined =
      undefined;
  private accessor sidebarHiddenPref_: PrefObject<boolean>|undefined =
      undefined;
  private accessor hideTopBarPref_: PrefObject<boolean>|undefined = undefined;
  protected accessor roundedFramePref_: PrefObject<boolean>|undefined =
      undefined;
  protected accessor tabDepthPref_: PrefObject<boolean>|undefined = undefined;
  private accessor customFramePref_: PrefObject<boolean>|undefined = undefined;

  override connectedCallback() {
    super.connectedCallback();

    this.setAttribute('aria-hidden', 'true');

    this.mirrorPrefs({
      'zelium.toolbar_on_top': 'toolbarOnTopPref_',
      'helium.browser.vertical_right_aligned': 'rightAlignedPref_',
      'zelium.sidebar_hidden': 'sidebarHiddenPref_',
      'zelium.hide_top_bar': 'hideTopBarPref_',
      'helium.browser.rounded_frame': 'roundedFramePref_',
      'zelium.tab_depth': 'tabDepthPref_',
      'browser.custom_chrome_frame': 'customFramePref_',
    });
  }

  /** The layout the picture shows: its own, or the one in use. */
  protected shownLayout_(): string {
    if (this.rows) {
      return 'sidebar';
    }
    return this.layout || (this.toolbarOnTopPref_?.value ? 'top' : 'sidebar');
  }

  /** The tabs in the sidebar: more of them fit in compact rows. */
  protected tabCount_(): number {
    return this.rows === 'compact' ? 6 : 5;
  }

  /** The palettes of the picture's layers, the lower one first. */
  protected layerSchemes_(): string[] {
    return this.scheme === 'device' ? ['light', 'dark'] : [this.scheme];
  }

  /**
   * Whether the sidebar is hidden ("Compact mode") and floats over the page
   * as a card.
   */
  protected isSideFloating_(): boolean {
    return !this.rows && !!this.sidebarHiddenPref_?.value;
  }

  /**
   * Whether the desktop draws the window's title bar and borders ("System
   * title bar"): a band above the window. The pref is the custom frame's,
   * which only Linux has.
   */
  protected hasSystemTitleBar_(): boolean {
    return !this.rows && this.customFramePref_?.value === false;
  }

  /**
   * Whether the bar on top hides with the sidebar ("Hide the top bar too"),
   * in a layout that has one.
   */
  protected isTopHidden_(): boolean {
    return this.isSideFloating_() && !!this.hideTopBarPref_?.value &&
        this.shownLayout_() !== 'sidebar';
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-layout-miniature': SettingsLayoutMiniatureElement;
  }
}

customElements.define(
    SettingsLayoutMiniatureElement.is, SettingsLayoutMiniatureElement);
