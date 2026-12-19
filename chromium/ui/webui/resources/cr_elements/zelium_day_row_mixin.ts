// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: what the rows of chrome://history and
 * chrome://downloads add to FocusRowMixinLit. A row that starts a day shows
 * the day's count in its header, and a row keeps the keyboard focus on its
 * controls when the list focuses the row again.
 */

// clang-format off
import type {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import {FocusRow} from '//resources/js/focus_row.js';

import {FocusRowMixinLit} from './focus_row_mixin_lit.js';
import type {FocusRowMixinLitInterface} from './focus_row_mixin_lit.js';
// clang-format on

type Constructor<T> = new (...args: any[]) => T;

/**
 * The rows in which a Shift+Tab is being handled. FocusRowMixinLit answers it
 * by focusing the row itself, which focus() must let through.
 */
const shiftTabbing: WeakSet<EventTarget> = new WeakSet();

function onKeydown(e: KeyboardEvent) {
  const row = e.currentTarget;
  if (row && e.key === 'Tab' && e.shiftKey) {
    shiftTabbing.add(row);
    setTimeout(() => shiftTabbing.delete(row));
  }
}

export const ZeliumDayRowMixin = <T extends Constructor<CrLitElement>>(
    superClass: T): T&Constructor<ZeliumDayRowMixinInterface> => {
  const superClassBase = FocusRowMixinLit(superClass);

  class ZeliumDayRowMixin extends superClassBase implements
      ZeliumDayRowMixinInterface {
    static get properties() {
      return {
        dayCount: {type: Number},
      };
    }

    accessor dayCount: number = 0;

    override connectedCallback() {
      super.connectedCallback();
      this.addEventListener('keydown', onKeydown, /* capture= */ true);
    }

    /**
     * cr-infinite-list focuses the row again after every change of its items,
     * and a running download changes them on each progress update. The row
     * taking the focus would drop it from the control the user was on, so a
     * visible control keeps it and a control the update hid hands it to its
     * equivalent.
     */
    override focus(options?: FocusOptions) {
      const active = this.shadowRoot.activeElement as HTMLElement|null;
      if (!active || shiftTabbing.has(this)) {
        super.focus(options);
        return;
      }
      if (FocusRow.isFocusable(active)) {
        return;
      }
      const row = this.getFocusRow();
      if (row.getFocusableElements().length > 0) {
        row.getEquivalentElement(active).focus(options);
      } else {
        super.focus(options);
      }
    }
  }

  return ZeliumDayRowMixin;
};

export interface ZeliumDayRowMixinInterface extends FocusRowMixinLitInterface {
  /**
   * The number of rows in the day this row starts, for the day's header. 0
   * hides it.
   */
  dayCount: number;
}
