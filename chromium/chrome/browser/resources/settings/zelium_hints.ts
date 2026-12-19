// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: keeps descriptions out of the settings rows. A row is
 * its name and its control. The description under the name is hidden and an
 * info mark stands after the name. The description opens as a tooltip while
 * the pointer or the focus is on the mark. It is the description itself that
 * opens, as a popover in the top layer, so no container clips it and its
 * links keep working from the keyboard. The pointer goes through it: the
 * tooltip goes as the pointer leaves the mark, also onto the tooltip, as the
 * user asked on 2026-12-13.
 *
 * The pages are Chromium's, each written in its own way, so this walks them
 * instead of changing each. watchZeliumHints() follows a shadow root and
 * every shadow root under it, as they come and change.
 */

/** A description is a block of muted text. */
const DESCRIPTION = [
  'div.secondary',
  'div.cr-secondary-text',
  'p.secondary',
  'p.cr-secondary-text',
].join(',');

/**
 * Muted text that is not a description and stays in sight: a value, a line of
 * a list entry, the note of an empty list, a name over a list.
 */
const KEPT = [
  '#defaultDownloadPath',
  '#account-subtitle',
  '#rwsMembership',
  '#noResults',
  '.text-elide',
  '.second-line',
  '.shortcut-list',
  '.target-info',
  '.protocol-default',
  '.protocol-protocol',
  '.list-item',
  '.no-sites',
  '.column-header',
].join(',');

/**
 * Elements whose rows show a value on their second line, as the counters of
 * the data to delete do, and not a description.
 */
const VALUE_HOSTS = 'settings-clear-browsing-data-dialog';

/** What can stand before a description without being the row's name. */
const NOT_A_NAME = [
  'button',
  'select',
  'input',
  'textarea',
  'img',
  'svg',
  'ul',
  'ol',
  'table',
  'hr',
  'br',
].join(',');

/** Siblings that draw nothing, which the search for a name steps over. */
const UNSEEN = 'template, dom-if, dom-repeat, style';

/** The class of an info mark. */
const MARK = 'zelium-hint-mark';

/** The attribute of a description that waits behind a mark. */
const HINT = 'zelium-hint';

/**
 * The attribute of a row that held a description and nothing else. The row
 * takes no room while the description is closed.
 */
const ALONE = 'zelium-hint-row';

/** The slot of settings-subpage that puts a mark after the page's title. */
const TITLE_SLOT = 'zelium-title-hint';

/** How long the tooltip stays after the pointer leaves, in milliseconds. */
const CLOSE_DELAY = 120;

/** How far the tooltip keeps from its mark and from the window's edges. */
const GAP = 6;
const EDGE = 8;

/**
 * The styles of the marks and of an open description. Every sheet of every
 * page comes before them, so what an open description needs is important.
 */
const STYLE = `
.${MARK} {
  background-color: var(--zl-faint);
  cursor: default;
  align-self: center;
  display: inline-block;
  flex: none;
  height: 14px;
  margin-inline-start: 6px;
  mask: var(--zl-icon-info) center / contain no-repeat;
  outline: none;
  pointer-events: auto;
  vertical-align: -2px;
  width: 14px;
}
.${MARK}:hover,
.${MARK}:focus-visible {
  background-color: var(--zl-foreground);
}
.${MARK}[slot] {
  margin-inline-start: 8px;
  vertical-align: 1px;
}
.${MARK}[hidden],
[${HINT}]:not(:popover-open) {
  display: none !important;
}
[${ALONE}] {
  display: contents !important;
}
[${HINT}]:popover-open {
  background: var(--zl-foreground) !important;
  border: 0 !important;
  border-radius: var(--zl-radius-md) !important;
  corner-shape: var(--zl-corner-shape);
  box-shadow: var(--zl-shadow-md) !important;
  box-sizing: border-box !important;
  color: var(--zl-background) !important;
  display: block !important;
  font: 400 12px/16px var(--zl-font-sans) !important;
  height: auto !important;
  inset: var(--zelium-hint-top, 0) auto auto var(--zelium-hint-left, 0)
      !important;
  letter-spacing: 0 !important;
  margin: 0 !important;
  max-width: 320px !important;
  min-height: 0 !important;
  opacity: 1 !important;
  overflow: visible !important;
  padding: 6px 12px !important;
  pointer-events: none !important;
  position: fixed !important;
  text-align: start !important;
  text-transform: none !important;
  text-wrap: pretty;
  white-space: normal !important;
  width: max-content !important;
}
[${HINT}]:popover-open :is(a, a[href]) {
  color: inherit !important;
  text-decoration: underline;
}
[${HINT}]:popover-open p {
  margin: 0;
}
[${HINT}]:popover-open p + p {
  margin-top: 6px;
}
`;

/** Where the mark of a description goes. */
type Anchor =
    // At the end of the row's name.
    {into: HTMLElement}|
    // Right before the description, after a name that is bare text.
    {before: HTMLElement}|
    // After the title of the subpage the description is about. `row` is the
    // row that held it alone, if one did.
    {title: HTMLElement, row: HTMLElement|null};

/** The words of `el`, with what its slots hold. */
function wordsOf(el: HTMLElement): string {
  let words = el.textContent || '';
  for (const slot of el.querySelectorAll('slot')) {
    for (const node of slot.assignedNodes({flatten: true})) {
      words += ` ${node.textContent || ''}`;
    }
  }
  return words.replace(/\s+/g, ' ').trim();
}

/** Whether `el` lies in the shadow tree of an element of VALUE_HOSTS. */
function isValue(el: HTMLElement): boolean {
  let root = el.getRootNode();
  while (root instanceof ShadowRoot) {
    if (root.host.matches(VALUE_HOSTS)) {
      return true;
    }
    root = root.host.getRootNode();
  }
  return false;
}

/** Whether `el` draws as a block, starting a line of its own. */
function isBlock(el: HTMLElement): boolean {
  const display = getComputedStyle(el).display;
  return display !== 'inline' && display !== 'contents' &&
      !display.startsWith('inline-');
}

/**
 * The element whose last line ends with the name's text, so that a mark
 * appended to it stands on that line. A name that ends in a block of its own
 * passes the mark on to that block.
 */
function textEndOf(name: HTMLElement): HTMLElement {
  let box = name;
  for (;;) {
    let last: Node|null = box.lastChild;
    while (last &&
           ((last instanceof Text && !last.data.trim()) ||
            last instanceof Comment ||
            (last instanceof HTMLElement &&
             (last.classList.contains(MARK) || last.hidden ||
              last.matches(UNSEEN))))) {
      last = last.previousSibling;
    }
    if (!(last instanceof HTMLElement) || last.localName === 'slot' ||
        last.localName.includes('-') || !isBlock(last)) {
      return box;
    }
    box = last;
  }
}

/** Whether nothing that draws stands before `el` in its parent. */
function isFirst(el: HTMLElement): boolean {
  for (let node = el.previousSibling; node; node = node.previousSibling) {
    if (node instanceof Text && node.data.trim()) {
      return false;
    }
    if (node instanceof HTMLElement && !node.hidden &&
        !node.classList.contains(MARK) && !node.matches(UNSEEN)) {
      return false;
    }
  }
  return true;
}

/** Whether `el` holds its parent's only content. */
function isAlone(el: HTMLElement): boolean {
  const parent = el.parentElement;
  if (!parent) {
    return false;
  }
  for (const node of parent.childNodes) {
    if (node === el) {
      continue;
    }
    if (node instanceof Text && node.data.trim()) {
      return false;
    }
    if (node instanceof HTMLElement && !node.classList.contains(MARK) &&
        !node.matches(UNSEEN)) {
      return false;
    }
  }
  return true;
}

class ZeliumHints {
  private observer_: MutationObserver =
      new MutationObserver(records => this.onMutations_(records));
  private sheet_: CSSStyleSheet = new CSSStyleSheet();
  private roots_: WeakSet<ShadowRoot> = new WeakSet();
  /** The mark of each description that has one. */
  private marks_: WeakMap<HTMLElement, HTMLElement> = new WeakMap();
  /** The description each mark opens. */
  private descriptions_: WeakMap<HTMLElement, HTMLElement> = new WeakMap();
  /** The description whose mark stands after each subpage's title. */
  private titled_: WeakMap<HTMLElement, HTMLElement> = new WeakMap();
  /** Elements seen before their definition loaded, by name. */
  private pending_: Map<string, Element[]> = new Map();
  private open_: HTMLElement|null = null;
  private closeTimer_: number = 0;

  constructor() {
    this.sheet_.replaceSync(STYLE);
    // The tooltip is fixed to the window, so it would leave its mark behind
    // on a scroll.
    window.addEventListener('scroll', () => this.close(), {
      capture: true,
      passive: true,
    });
  }

  /** Hints the descriptions under `root` and under what `root` holds. */
  watch(root: ShadowRoot) {
    if (this.roots_.has(root)) {
      return;
    }
    this.roots_.add(root);
    root.adoptedStyleSheets = [...root.adoptedStyleSheets, this.sheet_];
    this.observer_.observe(root, {
      attributeFilter: ['hidden', 'style'],
      attributes: true,
      characterData: true,
      childList: true,
      subtree: true,
    });
    for (const el of root.querySelectorAll('*')) {
      this.follow_(el);
    }
    this.scan_(root);
  }

  /** Closes the tooltip, if one is open. */
  close() {
    clearTimeout(this.closeTimer_);
    const description = this.open_;
    this.open_ = null;
    if (description?.isConnected && description.matches(':popover-open')) {
      description.hidePopover();
    }
  }

  private onMutations_(records: MutationRecord[]) {
    const changed = new Set<ShadowRoot>();
    for (const record of records) {
      const root = record.target.getRootNode();
      if (root instanceof ShadowRoot && this.roots_.has(root)) {
        changed.add(root);
      }
      for (const node of record.addedNodes) {
        if (node instanceof Element) {
          this.follow_(node);
          for (const el of node.querySelectorAll('*')) {
            this.follow_(el);
          }
        }
      }
    }
    for (const root of changed) {
      this.scan_(root);
    }
  }

  /**
   * Watches the shadow root of `el` when it is an element whose template may
   * hold descriptions. An element not defined yet is watched once it is.
   */
  private follow_(el: Element) {
    const name = el.localName;
    if (!name.includes('-')) {
      return;
    }
    // Controls and list entries hold no descriptions, cr-link-row apart. The
    // About page's muted text is the version and the legal notes.
    if (name !== 'cr-link-row' &&
        (/^(cr|iron|paper)-/.test(name) || name.endsWith('-entry') ||
         name === 'settings-about-page')) {
      return;
    }
    if (el.shadowRoot) {
      this.watch(el.shadowRoot);
      return;
    }
    if (customElements.get(name)) {
      return;
    }
    const waiting = this.pending_.get(name);
    if (waiting) {
      waiting.push(el);
      return;
    }
    this.pending_.set(name, [el]);
    customElements.whenDefined(name).then(() => {
      const elements = this.pending_.get(name) || [];
      this.pending_.delete(name);
      for (const element of elements) {
        if (element.shadowRoot) {
          this.watch(element.shadowRoot);
        }
      }
    });
  }

  /** Brings the marks under `root` in line with its descriptions. */
  private scan_(root: ShadowRoot) {
    for (const el of root.querySelectorAll<HTMLElement>(DESCRIPTION)) {
      this.hint_(el);
    }
    for (const mark of root.querySelectorAll<HTMLElement>(`.${MARK}`)) {
      const description = this.descriptions_.get(mark);
      if (!description || !description.isConnected ||
          this.marks_.get(description) !== mark) {
        mark.remove();
      }
    }
  }

  /** Puts `el` behind a mark if it is a description, and takes it out if not. */
  private hint_(el: HTMLElement) {
    const words = el.matches(KEPT) || isValue(el) ? '' : wordsOf(el);
    const anchor = words ? this.anchorOf_(el) : null;
    let mark = this.marks_.get(el);
    if (!anchor) {
      if (mark) {
        this.unhint_(el, mark);
      }
      return;
    }
    if (!mark) {
      mark = this.createMark_(el);
      el.setAttribute(HINT, '');
      el.setAttribute('popover', 'manual');
      // The settings search would count words nobody sees.
      el.setAttribute('no-search', '');
      el.addEventListener('focusin', () => this.keep_());
      el.addEventListener('focusout', () => this.closeSoon_());
    }
    if (mark.getAttribute('aria-label') !== words) {
      mark.setAttribute('aria-label', words);
    }
    // A template that keeps its rows while it is off hides them by style.
    const unseen = el.hidden || el.style.display === 'none';
    if (mark.hidden !== unseen) {
      mark.hidden = unseen;
    }
    if ('into' in anchor) {
      if (mark.parentNode !== anchor.into) {
        mark.removeAttribute('slot');
        anchor.into.appendChild(mark);
      }
    } else if ('before' in anchor) {
      if (mark.nextSibling !== el) {
        mark.removeAttribute('slot');
        el.before(mark);
      }
    } else {
      this.titled_.set(anchor.title, el);
      if (mark.parentNode !== anchor.title) {
        mark.slot = TITLE_SLOT;
        anchor.title.appendChild(mark);
      }
      if (anchor.row && !anchor.row.hasAttribute(ALONE)) {
        anchor.row.setAttribute(ALONE, '');
      }
    }
  }

  /** Shows `el` in its row again, as text without a mark. */
  private unhint_(el: HTMLElement, mark: HTMLElement) {
    if (this.open_ === el) {
      this.close();
    }
    this.marks_.delete(el);
    mark.remove();
    el.removeAttribute(HINT);
    el.removeAttribute('popover');
    el.removeAttribute('no-search');
    el.parentElement?.removeAttribute(ALONE);
  }

  private createMark_(el: HTMLElement): HTMLElement {
    const mark = document.createElement('span');
    mark.className = MARK;
    mark.tabIndex = 0;
    mark.setAttribute('role', 'img');
    this.marks_.set(el, mark);
    this.descriptions_.set(mark, el);
    mark.addEventListener('pointerenter', () => this.show_(mark));
    mark.addEventListener('pointerleave', () => this.closeSoon_());
    mark.addEventListener('focus', () => this.show_(mark));
    mark.addEventListener('blur', () => this.closeSoon_());
    mark.addEventListener('keydown', e => {
      if (e.key === 'Escape' && this.open_) {
        e.stopPropagation();
        this.close();
      }
    });
    // A click on the mark is not a click on the row it stands in. It opens
    // the tooltip where there is no pointer to hover with.
    mark.addEventListener('click', e => {
      e.preventDefault();
      e.stopPropagation();
      this.show_(mark);
    });
    return mark;
  }

  /**
   * Finds what `el` describes. Null when it describes nothing this can put a
   * mark on, and then it stays as it is.
   */
  private anchorOf_(el: HTMLElement): Anchor|null {
    for (let node = el.previousSibling; node; node = node.previousSibling) {
      if (node instanceof Text) {
        if (node.data.trim()) {
          return {before: el};
        }
        continue;
      }
      if (!(node instanceof HTMLElement) || node.hidden ||
          node.classList.contains(MARK) || node.matches(UNSEEN)) {
        continue;
      }
      if (node.matches(DESCRIPTION)) {
        // The second description of a name. One mark is enough for a row.
        return null;
      }
      if (node.localName.includes('-') || node.matches(NOT_A_NAME)) {
        break;
      }
      return {into: textEndOf(node)};
    }

    const parent = el.parentElement;
    if (!parent) {
      return null;
    }
    // A radio button's description is slotted after the label it draws.
    if (parent.matches('cr-radio-button, controlled-radio-button')) {
      return {before: el};
    }
    // A paragraph of its own on a subpage, or the first one of a block of
    // the subpage, is about the page.
    const subpage = el.closest<HTMLElement>('settings-subpage');
    if (!subpage) {
      return null;
    }
    let row: HTMLElement|null = null;
    if (parent !== subpage) {
      if (parent.parentElement !== subpage) {
        return null;
      }
      if (isAlone(el)) {
        row = parent;
      } else if (!isFirst(el)) {
        return null;
      }
    }
    const other = this.titled_.get(subpage);
    if (other && other !== el && other.isConnected &&
        this.marks_.get(other)?.parentNode === subpage) {
      return null;
    }
    return {title: subpage, row};
  }

  private show_(mark: HTMLElement) {
    clearTimeout(this.closeTimer_);
    const description = this.descriptions_.get(mark);
    if (!description || this.open_ === description) {
      return;
    }
    this.close();
    if (!description.isConnected || !description.hasAttribute(HINT)) {
      return;
    }
    description.showPopover();
    this.open_ = description;

    // Under the mark and centered on it, or over it where the window ends
    // below, and always inside the window.
    const at = mark.getBoundingClientRect();
    const size = description.getBoundingClientRect();
    const left = Math.max(
        EDGE,
        Math.min(
            at.left + at.width / 2 - size.width / 2,
            window.innerWidth - size.width - EDGE));
    const below = at.bottom + GAP;
    const above = at.top - GAP - size.height;
    const top =
        below + size.height > window.innerHeight - EDGE && above >= EDGE ?
        above :
        below;
    description.style.setProperty('--zelium-hint-left', `${left}px`);
    description.style.setProperty('--zelium-hint-top', `${top}px`);
  }

  private keep_() {
    clearTimeout(this.closeTimer_);
  }

  private closeSoon_() {
    clearTimeout(this.closeTimer_);
    this.closeTimer_ = setTimeout(() => this.close(), CLOSE_DELAY);
  }
}

let hints: ZeliumHints|null = null;

/**
 * Puts every description under `root`, and under the shadow roots it holds,
 * behind an info mark, now and as the pages render and change.
 */
export function watchZeliumHints(root: ShadowRoot) {
  hints = hints || new ZeliumHints();
  hints.watch(root);
}

/** Closes the open description, as when the page under it goes away. */
export function closeZeliumHint() {
  hints?.close();
}
