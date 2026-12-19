// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview 'settings-zelium-browser-language' is the row at the top of
 * the Languages page that picks the language of the browser's own interface
 * on Linux (docs/language-switch.md). The menu offers the system's language
 * and every language the browser has strings for, each by its name in itself
 * and, where that differs, in the language the browser runs in. The change
 * takes effect at the next start, so while the language picked is not the
 * one running, a Restart button stands beside the menu. The preferred
 * languages under the row, which websites get, stay as they are.
 */

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import '../relaunch_confirmation_dialog.js';

import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {RelaunchMixinLit, RestartType} from '../relaunch_mixin_lit.js';

import {getCss} from './zelium_browser_language.css.js';
import {getHtml} from './zelium_browser_language.html.js';
import type {BrowserLanguage, BrowserLanguageState, ZeliumBrowserLanguageProxy} from './zelium_browser_language_proxy.js';
import {ZeliumBrowserLanguageProxyImpl} from './zelium_browser_language_proxy.js';

export interface SettingsZeliumBrowserLanguageElement {
  $: {
    select: HTMLSelectElement,
  };
}

/**
 * `name` with its first letter upper case, as the names of languages stand
 * alone in a list. ICU writes many of them lower case (русский, español),
 * as they are written inside a sentence.
 */
function capitalize(name: string, locale: string): string {
  return name.replace(/\p{L}/u, letter => {
    try {
      return letter.toLocaleUpperCase(locale);
    } catch {
      // A locale that is no language tag, as one typed into Local State.
      return letter.toUpperCase();
    }
  });
}

const SettingsZeliumBrowserLanguageElementBase =
    RelaunchMixinLit(I18nMixinLit(CrLitElement));

export class SettingsZeliumBrowserLanguageElement extends
    SettingsZeliumBrowserLanguageElementBase {
  static get is() {
    return 'settings-zelium-browser-language';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      state_: {type: Object},
    };
  }

  protected accessor state_: BrowserLanguageState|null = null;

  private proxy_: ZeliumBrowserLanguageProxy =
      ZeliumBrowserLanguageProxyImpl.getInstance();

  override connectedCallback() {
    super.connectedCallback();
    this.proxy_.getBrowserLanguageState().then(state => {
      this.state_ = state;
    });
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);

    // The menu shows what the pref holds, also after a change the browser
    // refused, when the options themselves stay the same.
    const changedPrivateProperties =
        changedProperties as Map<PropertyKey, unknown>;
    if (changedPrivateProperties.has('state_') && this.state_) {
      this.$.select.value = this.state_.prefLocale;
    }
  }

  /** The languages of the menu, in the order of their names in themselves. */
  protected getLanguages_(): BrowserLanguage[] {
    if (!this.state_) {
      return [];
    }
    const collator = new Intl.Collator(undefined, {sensitivity: 'base'});
    return [...this.state_.languages].sort(
        (a, b) => collator.compare(a.nativeName, b.nativeName));
  }

  /**
   * A language's name in itself, and its name in the language the browser
   * runs in after a dash when that is another: "Deutsch — German".
   */
  protected getLanguageLabel_(language: BrowserLanguage): string {
    const nativeName = capitalize(language.nativeName, language.code);
    if (language.nativeName.toLocaleLowerCase() ===
        language.displayName.toLocaleLowerCase()) {
      return nativeName;
    }
    return `${nativeName} — ${language.displayName}`;
  }

  protected getSystemLabel_(): string {
    if (!this.state_) {
      return '';
    }
    return this.i18n(
        'zeliumBrowserLanguageSystem',
        capitalize(this.state_.systemLocaleName, this.state_.systemLocale));
  }

  protected getDescription_(): string {
    return this.i18n(
        this.state_?.isManaged ? 'zeliumBrowserLanguageManaged' :
                                 'zeliumBrowserLanguageDescription');
  }

  protected isDisabled_(): boolean {
    return !this.state_ || this.state_.isManaged;
  }

  /** Whether the browser will start in another language than it runs in. */
  protected isRestartNeeded_(): boolean {
    return !!this.state_ &&
        this.state_.targetLocale !== this.state_.runningLocale;
  }

  protected async onLanguageChange_() {
    const locale = this.$.select.value;
    try {
      this.state_ = await this.proxy_.setBrowserLanguage(locale);
    } catch {
      // Refused, as when --lang came to hold the pref: show what holds.
      this.state_ = await this.proxy_.getBrowserLanguageState();
    }
  }

  protected onRestartClick_() {
    this.performRestart(RestartType.RESTART);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-zelium-browser-language': SettingsZeliumBrowserLanguageElement;
  }
}

customElements.define(
    SettingsZeliumBrowserLanguageElement.is,
    SettingsZeliumBrowserLanguageElement);
