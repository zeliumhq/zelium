// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview What 'settings-main' does in zelium beyond Chromium's: it
 * shows the pages of a sidebar tab together, one after another, and starts
 * the cards, the info marks and the pointer focus tracking of the pages.
 */

import type {CrViewManagerElement} from 'chrome://resources/cr_elements/cr_view_manager/cr_view_manager.js';
import {trackPointerFocus} from 'chrome://resources/cr_elements/zelium_pointer_focus.js';

import {ensureLazyLoaded} from '../ensure_lazy_loaded.js';
import {routes} from '../route.js';
import type {Route} from '../router.js';
import {Router} from '../router.js';
import {watchZeliumCards} from '../zelium_cards.js';
import {closeZeliumHint, watchZeliumHints} from '../zelium_hints.js';
import {getZeliumTabPages} from '../zelium_tabs.js';

/**
 * Puts every description under `root` behind an info mark and the rows of
 * every group in a card, and keeps a click from leaving a focus ring on what
 * the page focuses after it.
 */
export function watchZeliumPages(root: ShadowRoot) {
  watchZeliumHints(root);
  watchZeliumCards(root);
  trackPointerFocus();
}

/**
 * Called when `route` becomes the page shown. Returns the pages to render
 * with it, those of its sidebar tab, and loads the lazy module when one of
 * them is in it. Empty when `route` shows alone.
 */
export function openZeliumTab(route: Route): Route[] {
  closeZeliumHint();
  const pages = getZeliumTabPages(route);
  for (const page of pages) {
    if (routes.ADVANCED && routes.ADVANCED.contains(page)) {
      ensureLazyLoaded();
    }
  }
  return pages;
}

/**
 * The ids of the views of `pages` that `switcher` has. Each view gets its
 * place among them as --zelium-order, which the styles of settings-main lay
 * the views out by.
 */
export function getZeliumTabViews(
    switcher: CrViewManagerElement, pages: Route[]): string[] {
  if (pages.length === 0) {
    return [];
  }
  const views = pages.map(page => page.section)
                    .filter(id => !!switcher.querySelector(`#${id}`));
  for (const view of switcher.querySelectorAll<HTMLElement>('[slot=view]')) {
    view.style.setProperty(
        '--zelium-order', String(Math.max(views.indexOf(view.id), 0)));
  }
  return views;
}

/**
 * Has the page in the view `id` show its own rows while another page of its
 * tab is the current one. A page index shows them only for its own route and
 * for the root, so it is told the root, with `route` as the one it leaves.
 */
async function showTabMate(
    switcher: CrViewManagerElement, id: string, route: Route,
    isCurrent: () => boolean) {
  const plugin = switcher.querySelector<HTMLElement&{
    currentRouteChanged?: (newRoute: Route, oldRoute?: Route) => void,
  }>(`#${id} > *`);
  if (!plugin) {
    return;
  }
  await customElements.whenDefined(plugin.localName);
  if (isCurrent() && routes.BASIC) {
    plugin.currentRouteChanged?.(routes.BASIC, route);
  }
}

/**
 * Called once `views`, the views of a tab, are switched to for `route`, whose
 * own view is `section`. Has the other views show their rows, and scrolls to
 * `section` when it is not the first, unless the route came from the history.
 * `isCurrent` says whether `route` is still the page shown.
 */
export async function showZeliumTabViews(
    switcher: CrViewManagerElement, views: string[], section: Element,
    route: Route, isCurrent: () => boolean) {
  for (const view of views) {
    if (view !== section.id) {
      showTabMate(switcher, view, route, isCurrent);
    }
  }
  if (views.length > 1 && views[0] !== section.id &&
      !Router.getInstance().lastRouteChangeWasPopstate()) {
    // The pages above it render first, the lazy ones once their module is
    // in, so the page is scrolled to after that.
    await ensureLazyLoaded();
    requestAnimationFrame(() => {
      if (isCurrent()) {
        section.scrollIntoView();
      }
    });
  }
}
