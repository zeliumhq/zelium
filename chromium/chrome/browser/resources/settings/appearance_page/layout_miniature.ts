// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview 'settings-layout-miniature' is a picture of the browser
 * window in a layout, drawn from the design tokens in the language of
 * design/layout-settings.html: the window's surface holds the sidebar and
 * the toolbar, and the page is a plain card inset in it. The sidebar is an
 * address pill, three Essentials and a few tab pills, with nothing finer.
 * It follows the side of the sidebar, what is hidden, where the hidden
 * sidebar floats as a card and the page and a docked sidebar take the room of
 * a hidden bar on top, the place of the address in that bar, the rounded
 * frame and raised tabs. It is a picture only, hidden from screen readers.
 */

import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './layout_miniature.css.js';
import {getHtml} from './layout_miniature.html.js';

type PrefObject<T> = chrome.settingsPrivate.PrefObject<T>;

/**
 * When the sidebar ("zelium.sidebar_hide") or the bar on top
 * ("zelium.top_bar_hide") hides: zelium::HideMode in sidebar_hide.h.
 */
export enum HideMode {
  NEVER = 0,
  IN_COMPACT_MODE = 1,
  ALWAYS = 2,
}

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

      toolbarOnTopPref_: {type: Object},
      rightAlignedPref_: {type: Object},
      compactModePref_: {type: Object},
      sidebarHidePref_: {type: Object},
      topBarHidePref_: {type: Object},
      centeredAddressBarPref_: {type: Object},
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

  private accessor toolbarOnTopPref_: PrefObject<boolean>|undefined = undefined;
  protected accessor rightAlignedPref_: PrefObject<boolean>|undefined =
      undefined;
  private accessor compactModePref_: PrefObject<boolean>|undefined = undefined;
  private accessor sidebarHidePref_: PrefObject<number>|undefined = undefined;
  private accessor topBarHidePref_: PrefObject<number>|undefined = undefined;
  private accessor centeredAddressBarPref_: PrefObject<boolean>|undefined =
      undefined;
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
      'zelium.sidebar_hidden': 'compactModePref_',
      'zelium.sidebar_hide': 'sidebarHidePref_',
      'zelium.top_bar_hide': 'topBarHidePref_',
      'zelium.centered_address_bar': 'centeredAddressBarPref_',
      'helium.browser.rounded_frame': 'roundedFramePref_',
      'zelium.tab_depth': 'tabDepthPref_',
      // <if expr="is_linux">
      'browser.custom_chrome_frame': 'customFramePref_',
      // </if>
    });
  }

  /** The layout the picture shows: its own, or the one in use. */
  protected shownLayout_(): string {
    return this.layout || (this.toolbarOnTopPref_?.value ? 'top' : 'sidebar');
  }

  /** The palettes of the picture's layers, the lower one first. */
  protected layerSchemes_(): string[] {
    return this.scheme === 'device' ? ['light', 'dark'] : [this.scheme];
  }

  /**
   * Whether a part that hides by `mode` (zelium::HideMode: 0 never, 1 in
   * compact mode, 2 always) is hidden now.
   */
  private isHiddenBy_(mode: number): boolean {
    return mode === HideMode.ALWAYS ||
        (mode === HideMode.IN_COMPACT_MODE && !!this.compactModePref_?.value);
  }

  /**
   * Whether the sidebar is hidden ("Hide the sidebar") and floats over the
   * page as a card.
   */
  protected isSideFloating_(): boolean {
    return this.isHiddenBy_(
        this.sidebarHidePref_?.value ?? HideMode.IN_COMPACT_MODE);
  }

  /**
   * Whether the address pill is off the middle of the bar on top ("Centered
   * bar" off): after the navigation buttons, at the bar's start.
   */
  protected isFieldAtStart_(): boolean {
    return this.centeredAddressBarPref_?.value === false;
  }

  /**
   * Whether the desktop draws the window's title bar and borders ("System
   * title bar"): a band above the window. The pref is the custom frame's,
   * which only Linux has.
   */
  protected hasSystemTitleBar_(): boolean {
    return this.customFramePref_?.value === false;
  }

  /**
   * Whether the bar on top is hidden ("Hide the top bar"), in a layout that
   * has one.
   */
  protected isTopHidden_(): boolean {
    return this.shownLayout_() !== 'sidebar' &&
        this.isHiddenBy_(this.topBarHidePref_?.value ?? HideMode.NEVER);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-layout-miniature': SettingsLayoutMiniatureElement;
  }
}

customElements.define(
    SettingsLayoutMiniatureElement.is, SettingsLayoutMiniatureElement);
