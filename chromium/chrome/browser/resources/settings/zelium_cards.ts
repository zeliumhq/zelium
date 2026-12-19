// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: holds the rows of every settings page in cards, as
 * native settings apps do. A settings-section or settings-subpage has its rows
 * as children, with headings (an h2, or a row that holds one and at most a
 * button) among them. Each run of rows between two headings becomes one card:
 * a raised surface with a 1 px edge and rounded corners and a hairline
 * between its rows. The headings stand between the cards as eyebrows. An
 * element whose shadow root has rows under a heading of its own, as
 * site-list does, is a group nested in its page and gets its cards inside.
 *
 * The pages are Chromium's, each written in its own way, so this marks the
 * rows with attributes instead of wrapping them, and a sheet it adopts into
 * every shadow root draws the cards. watchZeliumCards() follows a shadow root
 * and every shadow root under it, as they come and change. The same sheet
 * carries the styles of single pages (zelium_page_styles.ts).
 */

import {PAGE_STYLES} from './zelium_page_styles.js';

/** The elements whose children are rows. */
const CONTAINERS = 'settings-section, settings-subpage';

/** What a heading is. */
const HEADING = 'h2, h3';

/** What may stand beside a heading in the row that holds it. */
const HEADING_PARTS = [
  HEADING,
  'cr-button',
  'cr-icon-button',
  'cr-tooltip-icon',
  'cr-policy-pref-indicator',
  'cr-search-field',
  'a',
  '.secondary',
  '.cr-secondary-text',
  '.zelium-hint-mark',
].join(',');

/** Children that draw nothing, or draw in the top layer. */
const UNSEEN = [
  'template',
  'dom-if',
  'dom-repeat',
  'style',
  'slot',
  'script',
  'dialog',
  'cr-dialog',
  'cr-toast',
  'cr-toast-manager',
  'cr-action-menu',
  'cr-lazy-render',
  'cr-lazy-render-lit',
  'cr-tooltip',
  'paper-tooltip',
  '[zelium-hint]',
  '[zelium-hint-row]',
].join(',');

/**
 * The attribute of a row in a card. Its value holds "first" for the card's
 * first row, "last" for its last, "more" for a row that carries on the one
 * above it, and "block" for an element that would draw inline, as a custom
 * element without a display of its own does. Every other row has a hairline
 * over it, whether Chromium draws a separator there or not.
 */
const CARD = 'zelium-card';

/** The attribute of a heading between cards, "first" when nothing is above. */
const HEAD = 'zelium-card-head';

/**
 * The attribute of an empty element that only draws a rule between rows. The
 * card draws its own hairlines, so the rule goes.
 */
const RULE = 'zelium-card-rule';

/**
 * Rows that carry on the row above them, as the options a toggle opens do,
 * and take no hairline over them.
 */
const CONTINUATION = 'cr-collapse, iron-collapse, .continuation';

/**
 * The attribute of an element kept out of the cards that follows a card, and
 * keeps a gap from it.
 */
const AFTER = 'zelium-card-after';

/**
 * The attribute of an element whose children stand in the cards in its place,
 * and of one whose shadow root is a group of its own. Neither draws a box
 * that would move the cards off the column.
 */
const WRAP = 'zelium-card-wrap';
const NEST = 'zelium-card-nest';

/**
 * Elements kept out of the cards: one a page marks with zelium-no-card, and
 * the pictures and chips of the Appearance page, which stand on the page.
 */
const BARE =
    '[zelium-no-card], settings-miniature-cards, .chips, .address-stage';

/** A group of rows: a container, or the shadow root of a nested group. */
type Group = Element|ShadowRoot;

/**
 * The cards, and the values people may want to copy, which take back the text
 * selection settings-ui turns off.
 */
const STYLE = `
/* A row's hairline and edges come on top of its height, so a row whose own
 * min-height makes it, as System's proxy row, keeps the 44 px of the rows
 * around it instead of losing 1 or 2 px to them. */
[${CARD}] {
  --zelium-card-inner: calc(var(--zl-radius-lg) - 1px);
  background-color: var(--zl-card) !important;
  border-inline: 1px solid var(--zl-card-border) !important;
  box-sizing: content-box;
  margin: 0 !important;
}
[${CARD}]:not([${CARD}~='first'], [${CARD}~='more']) {
  border-top: 1px solid var(--zl-row-border) !important;
}
[${CARD}~='more'] {
  border-top: 0 !important;
}
[${CARD}~='gap'],
[${AFTER}] {
  margin-top: 16px !important;
}
[${RULE}] {
  display: none !important;
}
[${CARD}~='first'] {
  border-start-end-radius: var(--zl-radius-lg);
  border-start-start-radius: var(--zl-radius-lg);
  corner-shape: var(--zl-corner-shape);
  border-top: 1px solid var(--zl-card-border) !important;
}
[${CARD}~='last'] {
  border-bottom: 1px solid var(--zl-card-border) !important;
  border-end-end-radius: var(--zl-radius-lg);
  border-end-start-radius: var(--zl-radius-lg);
  corner-shape: var(--zl-corner-shape);
}
[${CARD}~='first'] {
  --zl-row-radius: var(--zelium-card-inner) var(--zelium-card-inner) 0 0;
}
[${CARD}~='last'] {
  --zl-row-radius: 0 0 var(--zelium-card-inner) var(--zelium-card-inner);
}
[${CARD}~='first'][${CARD}~='last'] {
  --zl-row-radius: var(--zelium-card-inner);
}
[${CARD}~='block'] {
  display: block !important;
}
[${HEAD}] {
  background: none !important;
  border: 0 !important;
  margin-block: 0 !important;
  min-height: 0 !important;
  padding: 24px 0 6px !important;
}
[${HEAD}='first'] {
  padding-top: 0 !important;
}
[${HEAD}='sub'] {
  padding-top: 4px !important;
}
[${WRAP}] {
  background: none !important;
  border: 0 !important;
  margin-inline: 0 !important;
  min-height: 0 !important;
  padding-inline: 0 !important;
}
[${NEST}] {
  display: block;
  margin-block: 0 !important;
  padding-inline: 0 !important;
}
[${HEAD}] :is(h2, h3) {
  margin: 0 !important;
  padding: 0 !important;
}

/* Everything in a card starts and ends on one rail, --cr-section-padding
 * inside its edges. A radio group that is a row of its own came out of a
 * wrapper whose padding the cards take away, and put its discs on the
 * card's edge: each option is a row of the card instead, on the rail, with
 * the card's hairline over it. The divider of a collapse radio stood after
 * its disc, and the first one shown drew one under the card's edge when an
 * option above it was hidden. */
:is(settings-radio-group, cr-radio-group)[${CARD}] {
  padding-inline: 0 !important;
}
:is(settings-radio-group, cr-radio-group)[${CARD}] > * {
  --settings-collapse-separator-line: none;
  padding-inline: var(--cr-section-padding);
}
:is(settings-radio-group, cr-radio-group)[${CARD}] > :not([hidden]) ~ * {
  border-top: var(--cr-separator-line);
}

/* Chromium's lists stand past the rows by --cr-section-indent-padding, which
 * put an empty list's note ("No sites added") 12 px deeper than every row
 * around it. In a card a list keeps the rail too. A note that is a row of
 * its own, as the search engines page's "Other saved search engines will
 * appear here", takes a row's 12 px above and below, as Chromium gives it
 * none and its card was a 20 px strip. */
.list-frame[${CARD}],
:host([${CARD}]) > .list-frame {
  padding-inline: var(--cr-section-padding) !important;
}
.list-frame[${CARD}]:not(:has(*)) {
  padding-block: var(--cr-section-vertical-padding);
}

/* A row's chevron ends on the rail, where a switch or a select does. The
 * glyph stands inside its 16 px box, 5.4 px from its end for lucide's
 * chevron-right, 3.4 px for chevron-down and 1.4 px for external-link, and
 * the button's own -8 px margin puts the box's end on the rail, so the
 * button reaches that much further. */
cr-link-row::part(icon),
cr-icon-button.subpage-arrow {
  margin-inline-end: -13px;
}
cr-link-row[external]::part(icon) {
  margin-inline-end: -9px;
}
cr-expand-button::part(icon) {
  margin-inline-end: -11px;
}
#defaultDownloadPath,
settings-search-engine-entry,
site-list-entry,
site-entry,
.list-item,
:host(settings-about-page) .secondary {
  user-select: text;
}
`;

/** A child of a container as this sorts it. */
interface Item {
  el: HTMLElement;
  kind: 'row'|'head'|'bare'|'rule'|'nest'|'wrap';
}

/**
 * What stands right above a group or an item: nothing on its page, a
 * heading, or something else, as a card or a picture.
 */
type Place = 'top'|'head'|'other';

/** Where the items of `items` before index `i` leave the item at `i`. */
function placeOf(items: Item[], i: number, start: Place): Place {
  for (let j = i - 1; j >= 0; j--) {
    const kind = items[j]?.kind;
    if (!kind || kind === 'rule' || kind === 'wrap') {
      continue;
    }
    return kind === 'head' ? 'head' : 'other';
  }
  return start;
}

/** Whether `el` is an empty div, which only draws a rule between rows. */
function isRule(el: Element): boolean {
  return el.localName === 'div' && !el.childElementCount &&
      !el.textContent?.trim();
}

/** Whether `el` draws nothing in the flow of its parent. */
function isUnseen(el: Element): boolean {
  if (!(el instanceof HTMLElement)) {
    return true;
  }
  if (el.hidden || el.matches(UNSEEN) || el.localName.endsWith('-dialog')) {
    return true;
  }
  return getComputedStyle(el).display === 'none';
}

/**
 * Whether `el` is a heading or a row that holds one with nothing beside it
 * but buttons, a description and marks.
 */
function isHeading(el: HTMLElement): boolean {
  if (el.matches(HEADING)) {
    return true;
  }
  if (!el.querySelector(HEADING)) {
    return false;
  }
  for (const child of el.children) {
    if (isUnseen(child) || child.matches(HEADING_PARTS)) {
      continue;
    }
    if (child.localName === 'div' && isHeading(child as HTMLElement)) {
      continue;
    }
    return false;
  }
  return true;
}

/**
 * Whether the shadow root of `el` is a group of its own: rows with a heading
 * among them, as site-list's name over its list. A heading in a dialog does
 * not count, and a root that holds containers groups itself through them.
 */
function isNested(el: HTMLElement): boolean {
  const root = el.shadowRoot;
  if (!root || /^(cr|iron|paper)-/.test(el.localName) ||
      root.querySelector(CONTAINERS)) {
    return false;
  }
  return Array.from(root.querySelectorAll(HEADING))
      .some(h => !h.closest('cr-dialog, dialog, [slot]'));
}

/**
 * Sorts the children of `parent` into rows, headings, nested groups and
 * elements kept out of the cards, in order. A child that holds headings among
 * its rows, or draws no box of its own, gives its children instead.
 */
function itemsOf(parent: Group, out: Item[] = []): Item[] {
  const top = parent instanceof ShadowRoot || parent.matches(CONTAINERS);
  return sortInto(parent.children, top, out);
}

/**
 * Sorts `children` as itemsOf() does. A slot gives the elements assigned to
 * it, which draw in its place.
 */
function sortInto(
    children: Iterable<Element>, top: boolean, out: Item[]): Item[] {
  for (const child of children) {
    if (child instanceof HTMLSlotElement) {
      sortInto(child.assignedElements({flatten: true}), false, out);
      continue;
    }
    if (top && child.hasAttribute('slot')) {
      continue;
    }
    // A rule this marked draws nothing by the sheet, and is still a rule: left
    // out as unseen, it would lose its mark, draw again and be marked on the
    // next frame, a 1 DIP line that came and went every other frame and
    // shook the rows under it.
    if (child.hasAttribute(RULE) && isRule(child)) {
      out.push({el: child as HTMLElement, kind: 'rule'});
      continue;
    }
    if (isUnseen(child)) {
      continue;
    }
    const el = child as HTMLElement;
    if (el.matches(BARE)) {
      out.push({el, kind: 'bare'});
    } else if (isNested(el)) {
      out.push({el, kind: 'nest'});
    } else if (isRule(el)) {
      out.push({el, kind: 'rule'});
    } else if (isHeading(el)) {
      out.push({el, kind: 'head'});
    } else if (
        el.querySelector(HEADING) ||
        getComputedStyle(el).display === 'contents') {
      out.push({el, kind: 'wrap'});
      itemsOf(el, out);
    } else {
      out.push({el, kind: 'row'});
    }
  }
  return out;
}

/** Sets `name` on `el` to `value`, or removes it for null, if it differs. */
function setAttr(el: Element, name: string, value: string|null) {
  if (el.getAttribute(name) === value) {
    return;
  }
  if (value === null) {
    el.removeAttribute(name);
  } else {
    el.setAttribute(name, value);
  }
}

class ZeliumCards {
  private observer_: MutationObserver =
      new MutationObserver(records => this.onMutations_(records));
  private resizeObserver_: ResizeObserver =
      new ResizeObserver(entries => this.onResize_(entries));
  private sheet_: CSSStyleSheet = new CSSStyleSheet();
  private roots_: WeakSet<ShadowRoot> = new WeakSet();
  /** The elements each container marked, so stale marks can go. */
  private marked_: WeakMap<Group, Set<HTMLElement>> = new WeakMap();
  /** The group each element under the resize observer stands for. */
  private sized_: WeakMap<Element, Group> = new WeakMap();
  /** Shadow roots that are groups nested in a container, and what stands
   * above each. */
  private nested_: WeakMap<ShadowRoot, Place> = new WeakMap();
  /** Elements seen before their definition loaded, by name. */
  private pending_: Map<string, Element[]> = new Map();
  /** Roots and containers to sort again on the next frame. */
  private dirtyRoots_: Set<ShadowRoot> = new Set();
  private dirtyContainers_: Set<Group> = new Set();
  private frame_: number = 0;

  constructor() {
    this.sheet_.replaceSync(STYLE + PAGE_STYLES);
  }

  /** Cards the rows under `root` and under what `root` holds. */
  watch(root: ShadowRoot) {
    if (this.roots_.has(root)) {
      return;
    }
    this.roots_.add(root);
    root.adoptedStyleSheets = [...root.adoptedStyleSheets, this.sheet_];
    this.observer_.observe(root, {
      attributeFilter: ['hidden', 'style', 'class'],
      attributes: true,
      childList: true,
      subtree: true,
    });
    for (const el of root.querySelectorAll('*')) {
      this.follow_(el);
    }
    this.schedule_(root);
  }

  private onMutations_(records: MutationRecord[]) {
    for (const record of records) {
      const root = record.target.getRootNode();
      if (root instanceof ShadowRoot && this.roots_.has(root)) {
        this.schedule_(root);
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
  }

  private onResize_(entries: ResizeObserverEntry[]) {
    for (const entry of entries) {
      const group = this.sized_.get(entry.target);
      if (group) {
        this.dirtyContainers_.add(group);
      }
    }
    this.schedule_(null);
  }

  private schedule_(root: ShadowRoot|null) {
    if (root) {
      this.dirtyRoots_.add(root);
    }
    if (this.frame_) {
      return;
    }
    this.frame_ = requestAnimationFrame(() => {
      this.frame_ = 0;
      const containers = new Set(this.dirtyContainers_);
      this.dirtyContainers_.clear();
      for (const dirty of this.dirtyRoots_) {
        if (this.nested_.has(dirty)) {
          containers.add(dirty);
        }
        for (const container of dirty.querySelectorAll(CONTAINERS)) {
          containers.add(container);
        }
      }
      this.dirtyRoots_.clear();
      for (const container of containers) {
        if (container.isConnected) {
          this.group_(container);
        }
      }
    });
  }

  /**
   * Watches the shadow root of `el` when it is an element whose template may
   * hold settings pages. An element not defined yet is watched once it is.
   */
  private follow_(el: Element) {
    const name = el.localName;
    if (!name.includes('-') || /^(cr|iron|paper)-/.test(name)) {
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

  /** Brings the cards of `container` in line with the rows it shows. */
  private group_(container: Group) {
    const host = container instanceof ShadowRoot ? container.host : container;
    if (!this.sized_.has(host)) {
      this.sized_.set(host, container);
      this.resizeObserver_.observe(host);
    }
    const start: Place = container instanceof ShadowRoot ?
        this.nested_.get(container) || 'other' :
        'top';
    const items = itemsOf(container);
    const marked = new Set<HTMLElement>();
    let run: HTMLElement[] = [];
    // Whether the card being gathered follows something other than a heading,
    // as a picture or a nested group, and needs a gap above it.
    let gap = false;
    const close = () => {
      run.forEach((el, i) => {
        const parts: string[] = [];
        if (i === 0) {
          parts.push('first');
          if (gap) {
            parts.push('gap');
          }
        }
        if (i === run.length - 1) {
          parts.push('last');
        }
        if (i > 0 && el.matches(CONTINUATION)) {
          parts.push('more');
        }
        // The sheet makes it a block, so the mark it had says it was inline.
        if (el.getAttribute(CARD)?.split(' ').includes('block') ||
            getComputedStyle(el).display === 'inline') {
          parts.push('block');
        }
        setAttr(el, CARD, parts.join(' '));
        setAttr(el, HEAD, null);
        marked.add(el);
      });
      run = [];
    };
    items.forEach((item, i) => {
      const place = placeOf(items, i, start);
      if (item.kind === 'row') {
        if (!run.length) {
          gap = place === 'other';
        }
        run.push(item.el);
        return;
      }
      if (item.kind === 'rule' || item.kind === 'wrap') {
        setAttr(item.el, item.kind === 'rule' ? RULE : WRAP, '');
        marked.add(item.el);
        return;
      }
      const after = !!run.length;
      close();
      if (item.kind === 'bare') {
        setAttr(item.el, AFTER, after ? '' : null);
        marked.add(item.el);
      } else if (item.kind === 'head') {
        const value = {top: 'first', head: 'sub', other: ''}[place];
        setAttr(item.el, HEAD, value);
        setAttr(item.el, CARD, null);
        marked.add(item.el);
      } else if (item.kind === 'nest' && item.el.shadowRoot) {
        const root = item.el.shadowRoot;
        this.watch(root);
        this.nested_.set(root, place);
        setAttr(item.el, NEST, '');
        setAttr(item.el, CARD, null);
        marked.add(item.el);
        this.group_(root);
      }
    });
    close();
    for (const el of this.marked_.get(container) || []) {
      if (!marked.has(el)) {
        setAttr(el, CARD, null);
        setAttr(el, HEAD, null);
        setAttr(el, RULE, null);
        setAttr(el, AFTER, null);
        setAttr(el, WRAP, null);
        setAttr(el, NEST, null);
      }
    }
    this.marked_.set(container, marked);
  }
}

let cards: ZeliumCards|null = null;

/**
 * Holds the rows under `root`, and under the shadow roots it holds, in cards,
 * now and as the pages render and change.
 */
export function watchZeliumCards(root: ShadowRoot) {
  cards = cards || new ZeliumCards();
  cards.watch(root);
}
