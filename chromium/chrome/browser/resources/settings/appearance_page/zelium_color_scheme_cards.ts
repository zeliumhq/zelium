// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview The color modes of the Appearance page as the cards of a
 * 'settings-miniature-cards', each a miniature of the window in the palette
 * of its mode.
 */

import {browserProxyFactory, ColorSchemeMode} from 'chrome://resources/cr_components/customize_color_scheme_mode/customize_color_scheme_mode.mojom-webui.js';

import type {MiniatureCard} from './miniature_cards.js';

/**
 * The palette the miniature of each color mode is drawn in, as
 * 'settings-layout-miniature' names them.
 */
const COLOR_SCHEME_MODE_PALETTES: Map<ColorSchemeMode, string> = new Map([
  [ColorSchemeMode.kLight, 'light'],
  [ColorSchemeMode.kDark, 'dark'],
  [ColorSchemeMode.kSystem, 'device'],
]);

/** The cards of the color modes, made once so the element keeps its list. */
let colorSchemeModeCards: MiniatureCard[]|null = null;

/**
 * The cards of the color modes in `options`. A card's value is its mode's
 * number.
 */
export function getColorSchemeModeCards(
    options: Array<{value: ColorSchemeMode, name: string}>): MiniatureCard[] {
  if (!colorSchemeModeCards) {
    colorSchemeModeCards = options.map(item => ({
      value: `${item.value}`,
      name: item.name,
      scheme: COLOR_SCHEME_MODE_PALETTES.get(item.value),
    }));
  }
  return colorSchemeModeCards;
}

/** A color mode's card was chosen. The browser answers with the mode. */
export function onColorSchemeModeCardSelect(e: CustomEvent<string>) {
  browserProxyFactory.getInstance().handler.setColorSchemeMode(
      Number(e.detail) as ColorSchemeMode);
}
