// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview The styles zelium adds to single elements of Chromium's
 * settings pages. zelium_cards.ts adopts them into every shadow root under
 * settings-main with its own, after the element's styles, so each rule names
 * its element as the host and applies nowhere else.
 */

export const PAGE_STYLES = `
/* A search hides the groups that hold none of its hits
 * (zelium_search_groups.ts). */
settings-section[hidden-by-search] {
  display: none;
}

/* The title of the page shown, over its groups. */
:host(settings-main) #pageTitle {
  color: var(--zl-foreground);
  font-size: 22px;
  font-weight: 600;
  letter-spacing: -0.015em;
  line-height: 28px;
  margin: 0 auto;
  max-width: var(--cr-centered-card-max-width);
}

/* The pages of a sidebar tab show one after another in the tab's order
 * (zelium_main.ts), each a group under its own name. */
:host(settings-main) cr-view-manager:not([show-all]) {
  display: flex;
  flex-direction: column;
}
:host(settings-main) cr-view-manager:not([show-all]) > .active {
  order: var(--zelium-order, 0);
  position: relative;
}

/* A group is its name as an eyebrow over a card of its rows. The group that
 * repeats the page's heading goes without its name and stands close under the
 * heading, except among search results, where the names tell the pages apart
 * (zelium_under_heading_mixin.ts). The space above a group is padding, as
 * pages also give the section .cr-centered-card-container, whose margin
 * outranks the host's. */
:host(settings-section) {
  padding-top: 24px;
}
:host(settings-section[under-heading]) {
  padding-top: 14px;
}
:host-context(html[zelium-searching]):host(settings-section[under-heading]) {
  padding-top: 24px;
}
:host(settings-section) #header {
  align-items: center;
  gap: 8px;
  margin-bottom: 6px;
  min-height: 20px;
  padding-inline-end: 0;
}
:host(settings-section) #header[hidden],
:host(settings-section[under-heading]) #header {
  display: none;
}
:host-context(html[zelium-searching]):host(settings-section[under-heading])
    #header:not([hidden]) {
  display: flex;
}
:host(settings-section) #header .title {
  color: var(--zl-muted-foreground);
  font-size: 13px;
  font-weight: 600;
  letter-spacing: 0;
  line-height: 20px;
  margin: 0;
  padding: 0;
}
:host(settings-section) #feedback {
  margin-block: -4px;
}
:host(settings-section) #card {
  background-color: transparent;
  border-radius: 0;
  box-shadow: none;
  color: var(--zl-foreground);
  overflow: visible;
}

/* A subpage has the page's heading and its rows on the page itself, as a
 * group's are. The back button hangs in the gutter before the column, level
 * with the heading's first line, so the heading starts where the rows under
 * it do. */
:host(settings-subpage:not(.multi-card)) {
  background-color: transparent;
  box-shadow: none;
}
@media (forced-colors: active) {
  :host(settings-subpage:not(.multi-card)) {
    border-inline: none;
  }
}
:host(settings-subpage) #headerLine {
  align-items: flex-start;
  border: none;
  display: flex;
  gap: 8px;
  min-height: 28px;
  padding: 0 0 14px;
  position: relative;
}
:host(settings-subpage) #title-icon {
  height: 28px;
  width: 28px;
}
:host(settings-subpage) #title-icon,
:host(settings-subpage) #favicon {
  margin-inline: 0 4px;
}
:host(settings-subpage) #favicon {
  align-self: center;
}
:host(settings-subpage) #closeButton {
  --cr-icon-button-fill-color: var(--zl-muted-foreground);
  --cr-icon-button-icon-size: 18px;
  --cr-icon-button-margin-end: 0;
  --cr-icon-button-margin-start: 0;
  --cr-icon-button-size: 28px;
  inset-block-start: 0;
  inset-inline-start: -40px;
  margin-inline: 0;
  position: absolute;
}
/* Narrow, the page has no gutter, and the button stands before the heading
 * on its line, with the search field wrapping under them when the line is
 * full. */
@media (max-width: 980px) {
  :host(settings-subpage) #headerLine {
    flex-wrap: wrap;
  }
  :host(settings-subpage) #closeButton {
    margin-inline-start: -4px;
    position: static;
  }
}
:host(settings-subpage) .cr-title-text {
  color: var(--zl-foreground);
  flex: 1;
  font-size: 22px;
  font-weight: 600;
  letter-spacing: -0.015em;
  line-height: 28px;
  margin: 0;
  min-width: 0;
  overflow: unset;
  text-overflow: unset;
  /* white-space goes before text-wrap, which sets one of its parts. */
  white-space: unset;
  text-wrap: balance;
}
:host(settings-subpage) cr-search-field {
  --cr-search-field-input-width: 200px;
  flex-shrink: 0;
  margin-inline-start: 8px;
}

/* The color mode's cards stand over the theme's row. */
:host(settings-appearance-page) #colorSchemeMode {
  margin-block: 4px 16px;
}

/* The buttons after the Theme and Toolbar links stand 8 px apart and end on
 * the card's rail, as a switch or a select does, so the Toolbar card's
 * switches under its button end where it ends. A 28 px button has 8 px above
 * and below it in its row, and in a card of that one row, as Theme's is,
 * nothing under it holds the rail: there the buttons keep the same 8 px from
 * the card's edge and sit evenly in its corner, where 12 px at the end and 8
 * above and below looked lopsided. appearance_page.css put 20 px after each,
 * which parted "Use GTK" and "Use QT" by 20 px, and its separator kept
 * another 16 px before them; the link's own padding is room enough. */
:host(settings-appearance-page) :is(#themeRow, #toolbarRow) cr-button {
  margin-inline-end: 0;
}
:host(settings-appearance-page) :is(#themeRow, #toolbarRow) cr-button +
    cr-button {
  margin-inline-start: 8px;
}
:host(settings-appearance-page) :is(#themeRow, #toolbarRow)
    cr-button:last-of-type {
  margin-inline-end: var(--cr-section-padding);
}
:host(settings-appearance-page)
    :is(#themeRow, #toolbarRow)[zelium-card~='first'][zelium-card~='last']
    cr-button:last-of-type {
  margin-inline-end: calc((var(--zl-row-height) - var(--cr-button-height)) / 2);
}
:host(settings-appearance-page) :is(#themeRow, #toolbarRow) .separator {
  margin-inline-end: 0;
}

/* A collapse radio keeps 12 px between its disc and its name, as
 * cr-radio-button does, instead of Chromium's 20. */
:host(settings-collapse-radio-button) {
  --cr-radio-button-label-spacing: 12px;
}

/* A row's control stands 16 px from its name. The description waits behind
 * an info mark after the name (zelium_hints.ts), so the row's own mark goes. */
:host(settings-toggle-button) {
  --cr-icon-button-margin-end: 16px;
}
:host(settings-toggle-button) #sub-label-icon {
  display: none;
}
:host(settings-toggle-button) #labelWrapper,
:host(settings-toggle-button) ::slotted([slot='more-actions']) {
  margin-inline-end: 16px !important;
}

/* A label slotted as a block keeps the info mark of its description on its
 * own line. */
:host(settings-checkbox) #label {
  align-items: center;
  display: flex;
}

/* The captions preview stands clear of the eyebrow over it, with the radius
 * of a card. */
:host(settings-captions-page) .preview-box {
corner-shape: var(--zl-corner-shape);
  border-radius: var(--zl-radius-lg);
  margin-top: 12px;
}

/* The languages header is one line, its description being behind a mark, so
 * the button stands in the middle of the row. */
:host(settings-languages-page) #addLanguages {
  margin-top: 0;
}

/* The memory saver options end the group without a gap of their own, so the
 * next group's eyebrow keeps the usual distance. */
:host(settings-memory-page) .memory-saver-radio-group {
  padding-block-end: 0;
}

/* All sites' sort select stands in a row of a row's height, with 8 px above
 * and below it, instead of touching the card's edge and the hairline. */
:host(all-sites) #sort {
  min-height: var(--zl-row-height);
}

/* The proxy row's name and button share one line. */
:host(settings-system-page) #proxy-single-source-container {
  align-items: center;
}

/* The Delete browsing data dialog keeps the spacing of the other dialogs,
 * and its lists of data types sit in bordered boxes instead of tinted ones. */
:host-context([zelium-ui]):host(settings-clear-browsing-data-dialog) {
  --cr-dialog-button-container-padding-bottom: 20px;
  --cr-dialog-button-container-padding-horizontal: 20px;
  --cr-dialog-button-container-padding-top: 16px;
  --cr-dialog-title-font-size: 15px;
  --cr-section-padding: 16px;
  --dbd-container-border-radius: var(--zl-radius-lg);
  --dbd-container-color: transparent;
  --dbd-container-stacked-border-radius: var(--zl-radius-sm);
}
:host(settings-clear-browsing-data-dialog) #checkboxContainer,
:host(settings-clear-browsing-data-dialog) #onExitCheckboxContainer,
:host(settings-clear-browsing-data-dialog) #showMoreButton {
  box-shadow: inset 0 0 0 1px var(--zl-border);
}

/* A site-list whose page draws its heading above it has no header of its
 * own. The list is a card under that heading and its Add button stands at the
 * end of the heading's line, over the 6 px between the heading and the
 * card. */
:host(site-list[heading-above]) #category {
  position: relative;
}
:host(site-list[heading-above]) #category > .cr-row.first {
  height: var(--cr-button-height);
  inset-inline-end: 0;
  justify-content: flex-end;
  min-height: 0;
  padding: 0;
  pointer-events: none;
  position: absolute;
  top: calc(-1 * var(--cr-button-height) - 1px);
}
:host(site-list[heading-above]) #listHeader {
  display: none;
}
:host(site-list[heading-above]) #addSite {
  pointer-events: auto;
}
`;
