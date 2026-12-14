// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview 'settings-miniature-cards' is a choice between a few cards,
 * each a miniature of the browser window with its name under it. The chosen
 * card is ringed. It is a radio group: the arrow keys move the choice, and
 * only the chosen card is a tab stop. The element does not store the choice.
 * It fires 'card-select' with the card's value and shows what `selected`
 * says.
 */

import './layout_miniature.js';

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getCss} from './miniature_cards.css.js';
import {getHtml} from './miniature_cards.html.js';

/** One card of a 'settings-miniature-cards'. */
export interface MiniatureCard {
  /** What 'card-select' carries when the card is chosen. */
  value: string;
  name: string;
  /** What screen readers hear after the name. */
  description?: string;
  /** The miniature's layout. Left out, it follows the layout in use. */
  layout?: string;
  /** The miniature's palette. Left out, it is the page's. */
  scheme?: string;
  /** A tab row style, to draw the sidebar's tabs instead of the window. */
  rows?: string;
}

export class SettingsMiniatureCardsElement extends CrLitElement {
  static get is() {
    return 'settings-miniature-cards';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      cards: {type: Array},
      selected: {type: String},
      label: {type: String},
      disabled: {type: Boolean},
    };
  }

  accessor cards: MiniatureCard[] = [];

  /** The value of the chosen card. */
  accessor selected: string = '';

  /** The group's name for screen readers. */
  accessor label: string = '';

  accessor disabled: boolean = false;

  /**
   * Whether the card is the group's tab stop: the chosen one, or the first
   * while none is chosen.
   */
  protected isTabStop_(card: MiniatureCard, index: number): boolean {
    const chosen = this.cards.some(item => item.value === this.selected);
    return chosen ? card.value === this.selected : index === 0;
  }

  private select_(value: string) {
    if (this.disabled || value === this.selected) {
      return;
    }
    this.fire('card-select', value);
  }

  protected onPickClick_(e: Event) {
    this.select_((e.currentTarget as HTMLElement).dataset['value']!);
  }

  /** The arrow keys choose the card before or after, around the ends. */
  protected onKeydown_(e: KeyboardEvent) {
    let step = 0;
    if (e.key === 'ArrowRight' || e.key === 'ArrowDown') {
      step = 1;
    } else if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') {
      step = -1;
    }
    if (step === 0 || this.disabled || this.cards.length === 0) {
      return;
    }
    e.preventDefault();

    const count = this.cards.length;
    const current =
        Math.max(0, this.cards.findIndex(c => c.value === this.selected));
    const next = (current + step + count) % count;
    this.shadowRoot.querySelectorAll<HTMLElement>('.pick')[next]?.focus();
    this.select_(this.cards[next].value);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-miniature-cards': SettingsMiniatureCardsElement;
  }
}

customElements.define(
    SettingsMiniatureCardsElement.is, SettingsMiniatureCardsElement);
