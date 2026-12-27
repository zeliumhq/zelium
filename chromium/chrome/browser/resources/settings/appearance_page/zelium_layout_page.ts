// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview
 * 'settings-zelium-layout-page' is the part of the Appearance
 * page about where things are in the window. The layout is chosen from two
 * miniatures of the window, which follow the other settings as they change.
 * Some switches the pictures show are chips under them, the rest are rows
 * in groups: Sidebar, Tabs, Address bar and Window. Under the layout's
 * chips, compact mode and what it hides: the sidebar and the top bar each
 * hide never, in compact mode or always. The 'tabs' and 'window'
 * slots take rows of those groups that the Appearance page owns.
 */

import '../controls/settings_dropdown_menu.js';
import '../controls/settings_slider.js';
import '../controls/settings_toggle_button.js';
import '../settings_page/settings_section.js';
import './miniature_cards.js';
import './pref_chip.js';
import './pref_segments.js';

import type {SliderTick} from 'chrome://resources/cr_elements/cr_slider/cr_slider.js';
import {PrefService} from '/shared/settings/prefs2/pref_service.js';
import {PrefServiceObserverMixinLit} from '/shared/settings/prefs2/pref_service_observer_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {DropdownMenuOptionList} from '../controls/settings_dropdown_menu.js';
import {loadTimeData} from '../i18n_setup.js';

import {getCss} from './zelium_layout_page.css.js';
import {getHtml} from './zelium_layout_page.html.js';
import {HideMode} from './layout_miniature.js';
import type {MiniatureCard} from './miniature_cards.js';

type PrefObject<T> = chrome.settingsPrivate.PrefObject<T>;

// The browser is always Helium's Vertical layout, and this pref
// chooses between its two arrangements: the toolbar in the sidebar, or in a
// bar across the top of the window.
const TOOLBAR_ON_TOP_PREF = 'zelium.toolbar_on_top';

// <if expr="is_linux">
// Chromium's "Use system title bar and borders", the other way round: on is
// the browser's own frame. The pref and the strings of its setting exist on
// Linux only, and reading them anywhere else breaks the page.
const CUSTOM_FRAME_PREF = 'browser.custom_chrome_frame';
// </if>

// The radii offered for the window's corners. Any other up to 40 is set in
// the pref itself.
const WINDOW_CORNER_RADII =
    [0, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 32, 36, 40];

// The range of the slider of `zelium.glass_window_opacity`, the opacity of the
// window's tint in percent from kMinGlassWindowOpacity to
// kMaxGlassWindowOpacity of glass_prefs.h, every whole percent. The pref's
// default is kDefaultGlassWindowOpacity, 85.
const GLASS_WINDOW_OPACITY_MIN = 25;
const GLASS_WINDOW_OPACITY_MAX = 100;

// The zoom the address bar's picture shows in its zoom indicator.
const SAMPLE_ZOOM = 1.1;

const ZeliumLayoutPageElementBase =
    PrefServiceObserverMixinLit(CrLitElement);

export class ZeliumLayoutPageElement extends
    ZeliumLayoutPageElementBase {
  static get is() {
    return 'settings-zelium-layout-page';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      toolbarOnTopPref_: {type: Object},
      compactModePref_: {type: Object},
      sidebarHidePref_: {type: Object},
      topBarHidePref_: {type: Object},
      customFramePref_: {type: Object},
      centeredLocationBarPref_: {type: Object},
      minimalLocationBarPref_: {type: Object},
      showProgressBarPref_: {type: Object},
      showZoomIndicatorPref_: {type: Object},
      layoutCards_: {type: Array},
      windowCornerRadiusOptions_: {type: Array},
      glassEnabledPref_: {type: Object},
      glassWindowPref_: {type: Object},
      glassWindowOpacityTicks_: {type: Array},
      hideModeOptions_: {type: Array},
    };
  }

  private accessor toolbarOnTopPref_: PrefObject<boolean>|undefined = undefined;
  private accessor compactModePref_: PrefObject<boolean>|undefined = undefined;
  private accessor sidebarHidePref_: PrefObject<number>|undefined = undefined;
  private accessor topBarHidePref_: PrefObject<number>|undefined = undefined;
  private accessor customFramePref_: PrefObject<boolean>|undefined = undefined;

  // <if expr="is_linux">
  /** Whether the desktop can draw the window's title bar and borders. */
  protected readonly showSystemTitleBar_: boolean =
      loadTimeData.getBoolean('showCustomChromeFrame');
  // </if>
  protected accessor centeredLocationBarPref_: PrefObject<boolean>|undefined =
      undefined;
  protected accessor minimalLocationBarPref_: PrefObject<boolean>|undefined =
      undefined;
  protected accessor showProgressBarPref_: PrefObject<boolean>|undefined =
      undefined;
  protected accessor showZoomIndicatorPref_: PrefObject<boolean>|undefined =
      undefined;

  protected accessor layoutCards_: MiniatureCard[] = [
    {
      value: 'sidebar',
      name: loadTimeData.getString('zeliumLayoutOnlySidebar'),
      description: loadTimeData.getString('zeliumLayoutOnlySidebarDescription'),
      layout: 'sidebar',
    },
    {
      value: 'top',
      name: loadTimeData.getString('zeliumLayoutTopToolbar'),
      description: loadTimeData.getString('zeliumToolbarOnTopDescription'),
      layout: 'top',
    },
  ];

  protected accessor windowCornerRadiusOptions_: DropdownMenuOptionList =
      WINDOW_CORNER_RADII.map(
          radius => ({value: radius, name: `${radius} px`}));

  /**
   * The corner styles of `zelium.corner_style`, with the values of
   * zelium::CornerStyle: 0 for squircles, the default, and 1 for round
   * corners. The browser and its pages take a change at once
   * (docs/squircles.md).
   */
  protected readonly cornerStyleOptions_ = [
    {value: 0, name: loadTimeData.getString('zeliumCornerStyleSquircle')},
    {value: 1, name: loadTimeData.getString('zeliumCornerStyleRound')},
  ];

  /** `zelium.glass_enabled`: "Reduced blur quality" shows while it is on. */
  protected accessor glassEnabledPref_: PrefObject<boolean>|undefined =
      undefined;

  /** `zelium.glass_window`: the opacity shows while the window is not solid. */
  protected accessor glassWindowPref_: PrefObject<boolean>|undefined =
      undefined;

  /**
   * The window's backgrounds. Solid turns `zelium.glass_window` off, the
   * others set `zelium.glass_window_blur` to zelium::WindowBlur: 1 for no
   * blur and 0 for the compositor's. On KDE the browser places the blur for
   * KWin by itself (docs/glass.md).
   */
  protected readonly glassWindowBlurOptions_ = [
    {value: null, name: loadTimeData.getString('zeliumGlassWindowSolid')},
    {value: 1, name: loadTimeData.getString('zeliumGlassWindowClear')},
    {value: 0, name: loadTimeData.getString('zeliumGlassWindowBlur')},
  ];

  /**
   * The slider's stops, one a percent, each labelled with its value as the
   * slider's tooltip shows it while hovered or dragged.
   */
  protected accessor glassWindowOpacityTicks_: SliderTick[] = (() => {
    const percent = new Intl.NumberFormat(undefined, {style: 'percent'});
    return Array.from(
        {length: GLASS_WINDOW_OPACITY_MAX - GLASS_WINDOW_OPACITY_MIN + 1},
        (_, i) => {
          const value = GLASS_WINDOW_OPACITY_MIN + i;
          return {value, label: percent.format(value / 100)};
        });
  })();

  /**
   * The tab row styles of `zelium.tab_row_style`, with the values of
   * zelium::TabRowStyle: 0 for comfortable rows, the default, and 1 for
   * compact.
   */
  protected readonly tabRowStyleOptions_ = [
    {value: 0, name: loadTimeData.getString('zeliumTabHeightComfortable')},
    {value: 1, name: loadTimeData.getString('zeliumTabHeightCompact')},
  ];

  /**
   * When the sidebar ("zelium.sidebar_hide") and the top bar
   * ("zelium.top_bar_hide") hide, with the values of zelium::HideMode.
   */
  protected accessor hideModeOptions_: DropdownMenuOptionList = [
    {value: HideMode.NEVER, name: loadTimeData.getString('zeliumHideNever')},
    {
      value: HideMode.IN_COMPACT_MODE,
      name: loadTimeData.getString('zeliumHideInCompactMode'),
    },
    {value: HideMode.ALWAYS, name: loadTimeData.getString('zeliumHideAlways')},
  ];

  /** The sample zoom as the address bar would write it, such as "110%". */
  protected readonly sampleZoom_: string =
      new Intl.NumberFormat(undefined, {style: 'percent'}).format(SAMPLE_ZOOM);

  override connectedCallback() {
    super.connectedCallback();

    this.mirrorPrefs({
      [TOOLBAR_ON_TOP_PREF]: 'toolbarOnTopPref_',
      'zelium.sidebar_hidden': 'compactModePref_',
      'zelium.sidebar_hide': 'sidebarHidePref_',
      'zelium.top_bar_hide': 'topBarHidePref_',
      // <if expr="is_linux">
      [CUSTOM_FRAME_PREF]: 'customFramePref_',
      // </if>
      'helium.browser.centered_location_bar': 'centeredLocationBarPref_',
      'helium.browser.minimal_location_bar': 'minimalLocationBarPref_',
      'helium.browser.show_progress_bar': 'showProgressBarPref_',
      'helium.browser.show_zoom_indicator': 'showZoomIndicatorPref_',
      'zelium.glass_enabled': 'glassEnabledPref_',
      'zelium.glass_window': 'glassWindowPref_',
    });
  }

  /** The value of the layout card in use, or none until the pref is read. */
  protected selectedLayout_(): string {
    if (!this.toolbarOnTopPref_) {
      return '';
    }
    return this.toolbarOnTopPref_.value ? 'top' : 'sidebar';
  }

  protected isLayoutEnforced_(): boolean {
    return this.toolbarOnTopPref_?.enforcement ===
        chrome.settingsPrivate.Enforcement.ENFORCED;
  }

  protected onLayoutCardSelect_(e: CustomEvent<string>) {
    PrefService.getInstance().setPrefValue(
        TOOLBAR_ON_TOP_PREF, e.detail === 'top');
  }

  /**
   * Whether "Window controls" does anything: not with the system title bar,
   * whose buttons are the desktop's.
   */
  protected canShowWindowControls_(): boolean {
    return this.customFramePref_?.value !== false;
  }

  /**
   * Whether the layout has a bar across the top, for the settings of that
   * bar: "Hide the top bar" and "Centered bar".
   */
  protected hasTopBar_(): boolean {
    return !!this.toolbarOnTopPref_?.value;
  }

  /**
   * Whether "Compact mode" can be switched: it hides anything, the sidebar or
   * the top bar being set to hide in compact mode, or it is on, so that it
   * can always be turned off. The defaults are the browser's.
   */
  protected hasCompactMode_(): boolean {
    return !!this.compactModePref_?.value ||
        (this.sidebarHidePref_?.value ?? HideMode.IN_COMPACT_MODE) ===
        HideMode.IN_COMPACT_MODE ||
        (this.hasTopBar_() &&
         this.topBarHidePref_?.value === HideMode.IN_COMPACT_MODE);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-zelium-layout-page': ZeliumLayoutPageElement;
  }
}

customElements.define(
    ZeliumLayoutPageElement.is,
    ZeliumLayoutPageElement);
