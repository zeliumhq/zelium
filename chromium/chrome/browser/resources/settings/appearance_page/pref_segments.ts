// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {PrefKeyObserverMixinLit} from '/shared/settings/prefs2/pref_key_observer_mixin_lit.js';
import {PrefService} from '/shared/settings/prefs2/pref_service.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './pref_segments.css.js';
import {getHtml} from './pref_segments.html.js';

const SettingsPrefSegmentsElementBase = PrefKeyObserverMixinLit(CrLitElement);

// A short list of mutually exclusive choices for a numeric preference.
// A null choice switches off the feature without losing its saved style.
export class SettingsPrefSegmentsElement extends SettingsPrefSegmentsElementBase {
  static get is() {
    return 'settings-pref-segments';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      label: {type: String},
      options: {type: Array},
      enabledPref: {type: Object},
    };
  }

  accessor label: string = '';
  accessor options: Array<{value: number|null, name: string}> = [];
  accessor enabledPref: chrome.settingsPrivate.PrefObject<boolean>|undefined =
      undefined;

  protected isDisabled_(): boolean {
    const enforced = chrome.settingsPrivate.Enforcement.ENFORCED;
    return !this.pref || this.pref.enforcement === enforced ||
        this.enabledPref?.enforcement === enforced ||
        (!this.enabledPref && this.options.some(o => o.value === null));
  }

  protected isSelected_(value: number|null): boolean {
    const selected = this.enabledPref?.value === false ? null : this.pref?.value;
    return selected === value;
  }

  protected onChange_(event: Event) {
    if (this.isDisabled_()) {
      return;
    }
    const input = event.currentTarget as HTMLInputElement;
    const value = this.options[Number(input.dataset['index'])].value;
    const prefs = PrefService.getInstance();
    if (value !== null) {
      prefs.setPrefValue(this.prefKey, value);
    }
    if (this.enabledPref && this.enabledPref.value !== (value !== null)) {
      prefs.setPrefValue(this.enabledPref.key, value !== null);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-pref-segments': SettingsPrefSegmentsElement;
  }
}

customElements.define(SettingsPrefSegmentsElement.is, SettingsPrefSegmentsElement);
