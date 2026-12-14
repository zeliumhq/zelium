// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview Appearance is one view of many groups. The search of the
 * views shows the whole view for one hit, so this hides the groups without a
 * hit for as long as there is a query.
 */

import type {SearchResult} from '../search_settings.js';

/**
 * The children of an element as the page shows them: what its shadow root
 * holds, or what is given to a slot, or else its own children.
 */
function shownChildren(element: Element): Element[] {
  if (element instanceof HTMLSlotElement) {
    return element.assignedElements();
  }
  return Array.from((element.shadowRoot || element).children);
}

/** The groups of settings under an element, in every shadow root below it. */
function findSections(element: Element): Element[] {
  if (element.localName === 'settings-section') {
    return [element];
  }
  return shownChildren(element).flatMap(findSections);
}

/**
 * Whether a search marked something under the element: a highlighted piece of
 * text, or the bubble it puts on a menu or a subpage's row. A group's rows are
 * its own children, its title is in its shadow root.
 */
function hasSearchHit(element: Element): boolean {
  if (element.classList.contains('search-highlight-wrapper') ||
      element.classList.contains('search-bubble')) {
    return true;
  }
  const children = element.shadowRoot ?
      [...element.shadowRoot.children, ...element.children] :
      shownChildren(element);
  return children.some(hasSearchHit);
}

/**
 * Sets 'hidden-by-search' on the groups in the top-level views of
 * `viewManager` that hold no hit of the search that gave `result`, and takes
 * it off the others. A canceled search changes nothing.
 */
export function hideGroupsWithoutHits(
    viewManager: Element, result: SearchResult) {
  if (result.canceled) {
    return;
  }
  const views =
      viewManager.querySelectorAll('[slot=view]:not([data-parent-view-id])');
  for (const section of Array.from(views).flatMap(findSections)) {
    section.toggleAttribute(
        'hidden-by-search', !result.wasClearSearch && !hasSearchHit(section));
  }
}
