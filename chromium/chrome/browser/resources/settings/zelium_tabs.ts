// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview The tabs of zelium's settings sidebar: which of Chromium's
 * pages each one shows, in which named area of the sidebar it stands, which
 * tab and heading belong to a route, and the tooltip of its items.
 */

import {loadTimeData} from './i18n_setup.js';
import {getTopLevelRoute, routes} from './route.js';
import type {Route} from './router.js';
import {Router} from './router.js';

/**
 * One tab of the settings sidebar. Its pages show one after another under the
 * tab's title, and its menu item opens the first of them. A tab may also be a
 * subpage that has an item of its own, as Site settings.
 */
export interface ZeliumTab {
  title: string;
  /**
   * The name of its menu item. It is the title, unless the area's name over
   * the item says part of it: Privacy and security is Privacy under Safety.
   */
  label: string;
  /** The item's icon, a name of the zl: set in cr_elements/icons.html.ts. */
  icon: string;
  pages: Route[];
}

/** A named group of tabs in the settings sidebar. */
export interface ZeliumArea {
  title: string;
  tabs: ZeliumTab[];
}

/**
 * The areas of the settings sidebar and their tabs, in its order. A tab
 * without a title of its own takes its first page's, and one without a label
 * its title. A page the profile does not have is left out of its tab, a tab
 * without pages out of its area and an area without tabs out of the sidebar.
 * A guest is left with the search engine alone.
 */
export function getZeliumAreas(): ZeliumArea[] {
  const r = routes;
  const areas: Array<{
    title: string,
    tabs: Array<{
      title?: string,
      label?: string,
      icon: string,
      pages: Array<Route|undefined>,
    }>,
  }> = [
    {
      title: loadTimeData.getString('zeliumMenuGroupBrowser'),
      tabs: [
        {
          title: loadTimeData.getString('generalPageTitle'),
          icon: 'zl:sliders',
          pages: [r.ON_STARTUP, r.DEFAULT_BROWSER],
        },
        {icon: 'zl:search', pages: [r.SEARCH]},
        {icon: 'zl:download', pages: [r.DOWNLOADS]},
        {icon: 'zl:languages', pages: [r.LANGUAGES]},
        {icon: 'zl:user', pages: [r.PEOPLE]},
      ],
    },
    {
      title: loadTimeData.getString('zeliumMenuGroupLook'),
      tabs: [
        {icon: 'zl:palette', pages: [r.APPEARANCE]},
        {icon: 'zl:accessibility', pages: [r.ACCESSIBILITY]},
      ],
    },
    {
      title: loadTimeData.getString('zeliumMenuGroupSafety'),
      tabs: [
        {
          label: loadTimeData.getString('zeliumMenuPrivacy'),
          icon: 'zl:shield',
          pages: [r.PRIVACY],
        },
        {
          title: loadTimeData.getString('siteSettings'),
          icon: 'zl:globe',
          pages: [r.SITE_SETTINGS],
        },
      ],
    },
    {
      title: loadTimeData.getString('zeliumMenuGroupAdvanced'),
      tabs: [
        {icon: 'zl:gauge', pages: [r.PERFORMANCE]},
        {icon: 'zl:wrench', pages: [r.SYSTEM]},
        {icon: 'zl:rotate-ccw', pages: [r.RESET]},
      ],
    },
  ];
  const result: ZeliumArea[] = [];
  for (const area of areas) {
    const tabs: ZeliumTab[] = [];
    for (const tab of area.tabs) {
      const pages = tab.pages.filter((page): page is Route => !!page);
      if (pages.length > 0) {
        const title = tab.title || pages[0].title || '';
        tabs.push({title, label: tab.label || title, icon: tab.icon, pages});
      }
    }
    if (tabs.length > 0) {
      result.push({title: area.title, tabs});
    }
  }
  return result;
}

/** Every tab of the settings sidebar, in its order. */
export function getZeliumTabs(): ZeliumTab[] {
  return getZeliumAreas().flatMap(area => area.tabs);
}

/**
 * The tab that holds `route`, whether `route` is one of its pages or a
 * subpage or dialog of one. Of two tabs that hold it, the one whose page is
 * nearer wins, so a page under Site settings belongs to that tab and not to
 * Privacy and security. Null for a route outside every tab, like About.
 */
export function getZeliumTab(route: Route): ZeliumTab|null {
  let found: ZeliumTab|null = null;
  let depth = -1;
  for (const tab of getZeliumTabs()) {
    for (const page of tab.pages) {
      if (page.depth > depth && page.contains(route)) {
        found = tab;
        depth = page.depth;
      }
    }
  }
  return found;
}

/**
 * The heading settings-main shows over `route`, which is the title of its
 * sidebar tab. The root shows the top-level page and has its heading, and a
 * dialog keeps the heading of the page under it. Empty for a subpage, which
 * has a heading of its own.
 */
export function getZeliumHeading(route: Route): string {
  if (route === routes.BASIC) {
    route = getTopLevelRoute();
  }
  while (route.isNavigableDialog && route.parent) {
    route = route.parent;
  }
  const parent = route.parent;
  if (!parent || (parent !== routes.BASIC && parent !== routes.ADVANCED)) {
    return '';
  }
  return getZeliumTab(route)?.title || route.title || '';
}

/**
 * The pages that show together for `route`: those of its sidebar tab, while
 * `route` is one of several. Empty when `route` shows alone, as the only page
 * of its tab, a subpage, a dialog or About does.
 */
export function getZeliumTabPages(route: Route): Route[] {
  const tab = getZeliumTab(route);
  return tab && tab.pages.length > 1 && tab.pages.includes(route) ? tab.pages :
                                                                    [];
}

/** Whether a tab of the sidebar has the page at `path` among its pages. */
export function isZeliumTabPath(path: string|null): boolean {
  return getZeliumTabs().some(
      tab => tab.pages.some(page => page.path === path));
}

/**
 * The path of the menu item to light for `route`, which is the first page of
 * its sidebar tab. The root shows the top-level page, so that page's item is
 * lit, unless the root lists search results from every page. Null for a route
 * outside every tab.
 */
export function getZeliumMenuPath(route: Route): string|null {
  if (route === routes.BASIC &&
      !Router.getInstance().getQueryParameters().has('search')) {
    route = getTopLevelRoute();
  }
  return getZeliumTab(route)?.pages[0]?.path ?? null;
}

/**
 * The mouseover handler of the settings sidebar. It gives an item whose name
 * ends in an ellipsis the whole name as its tooltip when the pointer comes
 * over it, and takes it away again once the name fits. Extensions keeps a
 * tooltip of its own.
 */
export function onZeliumMenuMouseover(e: MouseEvent) {
  const item = (e.target as Element).closest<HTMLElement>(
      '.cr-nav-menu-item:not(#extensionsLink)');
  const label = item?.querySelector<HTMLElement>('.menu-label');
  if (!item || !label) {
    return;
  }
  if (label.scrollWidth > label.clientWidth) {
    item.title = label.textContent || '';
  } else {
    item.removeAttribute('title');
  }
}
