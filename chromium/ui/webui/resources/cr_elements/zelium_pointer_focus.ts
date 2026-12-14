// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: native apps show a focus ring only to someone who
 * moves the focus with the keyboard. A browser shows it on an element a script
 * focuses after a click too, as a page does when it opens a subpage or comes
 * back from one. While the last input came from the pointer, this sets the
 * zelium-pointer attribute on the document's root, under which
 * zelium_tokens.css clears the ring tokens. A key that moves or uses the
 * focus takes the attribute off.
 */

/** Keys after which the focus ring shows again. */
const NAVIGATION_KEYS: ReadonlySet<string> = new Set([
  'Tab',
  'ArrowUp',
  'ArrowDown',
  'ArrowLeft',
  'ArrowRight',
  'Home',
  'End',
  'PageUp',
  'PageDown',
  'Enter',
  ' ',
  'Escape',
  'F6',
]);

const ATTRIBUTE = 'zelium-pointer';

const tracked: WeakSet<Document> = new WeakSet();

/**
 * Follows the input of `doc` from now on. The page starts as if the pointer
 * had opened it, since a page opened from the browser's menu or a link has no
 * input of its own yet. Calling it again for the same document does nothing.
 */
export function trackPointerFocus(doc: Document = document) {
  if (tracked.has(doc)) {
    return;
  }
  tracked.add(doc);
  const root = doc.documentElement;
  root.setAttribute(ATTRIBUTE, '');
  doc.addEventListener('pointerdown', () => {
    if (!root.hasAttribute(ATTRIBUTE)) {
      root.setAttribute(ATTRIBUTE, '');
    }
  }, true);
  doc.addEventListener('keydown', e => {
    if (NAVIGATION_KEYS.has(e.key) && root.hasAttribute(ATTRIBUTE)) {
      root.removeAttribute(ATTRIBUTE);
    }
  }, true);
}
