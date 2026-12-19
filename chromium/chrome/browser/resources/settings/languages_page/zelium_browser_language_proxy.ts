// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: talks to ZeliumBrowserLanguageHandler, which reads
 * and sets the browser language, intl.app_locale in Local State
 * (docs/language-switch.md).
 */

import {sendWithPromise} from 'chrome://resources/js/cr.js';

/** A language the browser's interface can be in. */
export interface BrowserLanguage {
  /** The locale, as en-US or de. */
  code: string;
  /** Its name in itself, as Deutsch. */
  nativeName: string;
  /** Its name in the language the browser runs in, as German. */
  displayName: string;
}

export interface BrowserLanguageState {
  /** The locale the browser runs in. */
  runningLocale: string;
  /** The locale the pref names, '' for the system's. */
  prefLocale: string;
  /** The locale the browser will run in after a restart. */
  targetLocale: string;
  /** The locale the environment (LANGUAGE, LANG, ...) gives. */
  systemLocale: string;
  /** The name of `systemLocale` in itself. */
  systemLocaleName: string;
  /** Whether --lang or a policy holds the pref. */
  isManaged: boolean;
  languages: BrowserLanguage[];
}

export interface ZeliumBrowserLanguageProxy {
  getBrowserLanguageState(): Promise<BrowserLanguageState>;

  /**
   * Sets the browser language, '' for the system's, and resolves with the new
   * state. Rejects a change the browser refuses.
   */
  setBrowserLanguage(locale: string): Promise<BrowserLanguageState>;
}

export class ZeliumBrowserLanguageProxyImpl implements
    ZeliumBrowserLanguageProxy {
  getBrowserLanguageState() {
    return sendWithPromise<BrowserLanguageState>('getBrowserLanguageState');
  }

  setBrowserLanguage(locale: string) {
    return sendWithPromise<BrowserLanguageState>('setBrowserLanguage', locale);
  }

  static getInstance(): ZeliumBrowserLanguageProxy {
    return instance || (instance = new ZeliumBrowserLanguageProxyImpl());
  }

  static setInstance(obj: ZeliumBrowserLanguageProxy) {
    instance = obj;
  }
}

let instance: ZeliumBrowserLanguageProxy|null = null;
