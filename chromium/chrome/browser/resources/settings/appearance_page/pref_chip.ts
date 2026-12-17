// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview 'settings-pref-chip' is a boolean pref as a chip: an icon and
 * a short label in a bordered button that is washed and edged while the pref
 * is on. Chips stand side by side under a picture that shows what they
 * change. The detail a row would put behind its info mark is the chip's
 * tooltip: it shows while the pointer is on the chip and while the keyboard
 * has moved the focus to it, and goes when the pointer leaves or presses,
 * the focus leaves, or the window loses the focus.
 *
 * `inverted` lights the chip while the pref is off, for a pref that says
 * the opposite of the chip's name.
 *
 * Example:
 *
 *    <settings-pref-chip pref-key="helium.browser.rounded_frame"
 *        icon="frame" label="Rounded frame"
 *        name="Show a rounded frame around web contents">
 *    </settings-pref-chip>
 */

import 'chrome://resources/cr_elements/cr_tooltip/cr_tooltip.js';

import type {CrTooltipElement} from 'chrome://resources/cr_elements/cr_tooltip/cr_tooltip.js';

import {PrefKeyObserverMixinLit} from '/shared/settings/prefs2/pref_key_observer_mixin_lit.js';
import {PrefService} from '/shared/settings/prefs2/pref_service.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './pref_chip.css.js';
import {getHtml} from './pref_chip.html.js';

/** The outline of a rectangle with rounded corners, as lucide draws it. */
const FRAME = 'M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5' +
    'a2 2 0 0 1 2-2z';

/**
 * The icons a chip can carry, by name: the outlines of lucide (lucide.dev,
 * ISC license) on its 24 px grid, each as one path.
 */
const ICON_PATHS: Map<string, string> = new Map([
  ['align-center', 'M21 5H3M17 12H7M19 19H5'],
  // A field split by the middle line of the window, in lucide's manner.
  [
    'center-bar',
    'M12 3v18M9 8H6a2 2 0 0 0-2 2v4a2 2 0 0 0 2 2h3' +
        'M15 8h3a2 2 0 0 1 2 2v4a2 2 0 0 1-2 2h-3',
  ],
  [
    'frame',
    FRAME + 'M9 8h6a1 1 0 0 1 1 1v6a1 1 0 0 1-1 1H9a1 1 0 0 1-1-1V9' +
        'a1 1 0 0 1 1-1z',
  ],
  [
    'globe',
    'M2 12a10 10 0 1 0 20 0a10 10 0 1 0-20 0' +
        'M12 2a14.5 14.5 0 0 0 0 20a14.5 14.5 0 0 0 0-20M2 12h20',
  ],
  [
    'loader',
    'M12 2v4M16.2 7.8l2.9-2.9M18 12h4M16.2 16.2l2.9 2.9M12 18v4' +
        'M4.9 19.1l2.9-2.9M2 12h4M4.9 4.9l2.9 2.9',
  ],
  ['panel-left', FRAME + 'M9 3v18'],
  ['panel-right', FRAME + 'M15 3v18'],
  ['panel-top', FRAME + 'M3 9h18'],
  // Maximize and close, as a window's title bar has them.
  ['window-controls', 'M1.5 7h10v10h-10zM14.5 8l8 8M22.5 8l-8 8'],
  [
    'zoom-in',
    'M3 11a8 8 0 1 0 16 0a8 8 0 1 0-16 0M21 21l-4.3-4.3M11 8v6M8 11h6',
  ],
]);

const SettingsPrefChipElementBase = PrefKeyObserverMixinLit(CrLitElement);

export class SettingsPrefChipElement extends SettingsPrefChipElementBase {
  static get is() {
    return 'settings-pref-chip';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      icon: {type: String},
      label: {type: String},
      name: {type: String},
      description: {type: String},
      disabled: {type: Boolean},
      inverted: {type: Boolean},
    };
  }

  /** The name of one of the icons in ICON_PATHS. */
  accessor icon: string = '';

  /** The short text on the chip. */
  accessor label: string = '';

  /**
   * The setting's full name, when the label is a shortening of it. Screen
   * readers hear it in place of the label.
   */
  accessor name: string = '';

  /** What the setting does, in a sentence. */
  accessor description: string = '';

  accessor disabled: boolean = false;

  /** Whether the chip is lit while the pref is off. */
  accessor inverted: boolean = false;

  private readonly hideTooltipListener_ = () => this.hideTooltip_();

  override connectedCallback() {
    super.connectedCallback();
    window.addEventListener('blur', this.hideTooltipListener_);
    document.addEventListener('visibilitychange', this.hideTooltipListener_);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    window.removeEventListener('blur', this.hideTooltipListener_);
    document.removeEventListener('visibilitychange', this.hideTooltipListener_);
  }

  /** Whether the pref is on. */
  get checked(): boolean {
    return this.isChecked_();
  }

  protected isChecked_(): boolean {
    return !!this.pref?.value !== this.inverted;
  }

  /** The outline of the chip's icon, or nothing for an unknown name. */
  protected getIconPath_(): string {
    return ICON_PATHS.get(this.icon) || '';
  }

  /** A pref that a policy or an extension holds cannot be changed here. */
  protected isDisabled_(): boolean {
    return this.disabled || !this.pref ||
        this.pref.enforcement === chrome.settingsPrivate.Enforcement.ENFORCED;
  }

  /**
   * The tooltip's text: the description, or else the full name when the
   * label shortens it.
   */
  protected getTooltip_(): string {
    return this.description || (this.name !== this.label ? this.name : '');
  }

  /**
   * The tooltip is in manual mode. On its own, cr-tooltip shows for any focus
   * of the chip: after a click, and again whenever the window gets the focus
   * back with the chip focused, when no pointer is near. Nor did it go when
   * the pointer moved onto the tooltip itself, which lies over the chip
   * below.
   */
  private getTooltipElement_(): CrTooltipElement|null {
    return this.shadowRoot.querySelector('cr-tooltip');
  }

  protected onChipPointerenter_(e: PointerEvent) {
    if (e.pointerType !== 'touch') {
      this.getTooltipElement_()?.show();
    }
  }

  protected onChipPointerleave_() {
    this.hideTooltip_();
  }

  protected onChipPointerdown_() {
    this.hideTooltip_();
  }

  protected onChipFocus_() {
    if (this.shadowRoot.querySelector('#chip')?.matches(':focus-visible')) {
      this.getTooltipElement_()?.show();
    }
  }

  protected onChipBlur_() {
    this.hideTooltip_();
  }

  protected onChipKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      this.hideTooltip_();
    }
  }

  private hideTooltip_() {
    this.getTooltipElement_()?.hide();
  }

  protected onClick_() {
    if (this.isDisabled_()) {
      return;
    }
    PrefService.getInstance().setPrefValue(this.prefKey, !this.pref?.value);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-pref-chip': SettingsPrefChipElement;
  }
}

customElements.define(SettingsPrefChipElement.is, SettingsPrefChipElement);
