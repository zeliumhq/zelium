// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {ZeliumLayoutPageElement} from './zelium_layout_page.js';

export function getHtml(this: ZeliumLayoutPageElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<settings-section page-title="$i18n{layoutPageTitle}">
  <settings-miniature-cards id="browserLayout" label="$i18n{browserLayout}"
      .cards="${this.layoutCards_}" selected="${this.selectedLayout_()}"
      ?disabled="${this.isLayoutEnforced_()}"
      @card-select="${this.onLayoutCardSelect_}">
  </settings-miniature-cards>
  <div class="chips">
    <settings-pref-chip id="roundedFrame"
        pref-key="helium.browser.rounded_frame" icon="frame"
        label="$i18n{zeliumRoundedFrame}" name="$i18n{roundedFrame}">
    </settings-pref-chip>
    ${this.showSystemTitleBar_ ? html`
      <settings-pref-chip id="systemTitleBar"
          pref-key="browser.custom_chrome_frame" inverted icon="panel-top"
          label="$i18n{zeliumSystemTitleBar}"
          name="$i18n{showWindowDecorations}"
          description="$i18n{zeliumSystemTitleBarDescription}">
      </settings-pref-chip>
    ` : ''}
    <settings-pref-chip id="windowControls"
        pref-key="zelium.window_controls" icon="window-controls"
        label="$i18n{zeliumWindowControls}"
        description="$i18n{zeliumWindowControlsDescription}"
        ?disabled="${!this.canShowWindowControls_()}">
    </settings-pref-chip>
  </div>
  <div class="chips">
    <settings-pref-chip id="sidebarHidden"
        pref-key="zelium.sidebar_hidden" icon="maximize"
        label="$i18n{browserZenMode}"
        description="$i18n{browserZenModeDescription}">
    </settings-pref-chip>
    <settings-pref-chip id="hideTopBar"
        pref-key="zelium.hide_top_bar" icon="panel-top-close"
        label="$i18n{zeliumHideTopBar}"
        description="$i18n{zeliumHideTopBarDescription}"
        ?disabled="${!this.canHideTopBar_()}">
    </settings-pref-chip>
  </div>
</settings-section>

<settings-section page-title="$i18n{zeliumGroupSidebar}">
  <settings-toggle-button id="sidebarOnRight"
      pref-key="helium.browser.vertical_right_aligned"
      label="$i18n{zeliumSidebarOnRight}">
  </settings-toggle-button>
  <settings-toggle-button class="hr" id="showVerticalTabsExpandOnHover"
      pref-key="vertical_tabs.expand_on_hover"
      label="$i18n{zeliumSidebarAtEdge}"
      sub-label="$i18n{zeliumSidebarAtEdgeDescription}">
  </settings-toggle-button>
  <settings-toggle-button class="hr"
      pref-key="zelium.dim_unloaded_essentials"
      label="$i18n{zeliumDimUnloadedEssentials}"
      sub-label="$i18n{zeliumDimUnloadedEssentialsDescription}">
  </settings-toggle-button>
</settings-section>

<settings-section page-title="$i18n{zeliumGroupTabs}">
  <div class="cr-row first" id="tabHeightRow">
    <div class="flex cr-padded-text">
      <div>$i18n{zeliumTabHeight}</div>
      <div class="cr-secondary-text">$i18n{zeliumTabHeightDescription}</div>
    </div>
    <settings-dropdown-menu id="tabRowStyle" label="$i18n{zeliumTabHeight}"
        pref-key="zelium.tab_row_style"
        .menuOptions="${this.tabRowStyleOptions_}">
    </settings-dropdown-menu>
  </div>
  <settings-toggle-button class="hr" id="tabDepth"
      pref-key="zelium.tab_depth" label="$i18n{zeliumTabDepth}"
      sub-label="$i18n{zeliumTabDepthDescription}">
  </settings-toggle-button>
  <settings-toggle-button class="hr" id="treeTabs"
      pref-key="zelium.tree_tabs" label="$i18n{zeliumTreeTabs}"
      sub-label="$i18n{zeliumTreeTabsDescription}">
  </settings-toggle-button>
  <settings-toggle-button class="hr"
      pref-key="zelium.dim_unloaded_tabs"
      label="$i18n{zeliumDimUnloadedTabs}"
      sub-label="$i18n{zeliumDimUnloadedTabsDescription}">
  </settings-toggle-button>
  <slot name="tabs"></slot>
</settings-section>

<settings-section page-title="$i18n{zeliumGroupAddressBar}">
  <div id="addressBar" class="address-stage" aria-hidden="true" no-search>
    <div class="address-desk">
      <div class="address-field"
          ?centered="${!!this.centeredLocationBarPref_?.value}"
          ?minimal="${!!this.minimalLocationBarPref_?.value}"
          ?progress="${!!this.showProgressBarPref_?.value}"
          ?zoom="${!!this.showZoomIndicatorPref_?.value}">
        <svg viewBox="0 0 24 24">
          <path d="M14 17H5"></path><path d="M19 7h-9"></path>
          <circle cx="17" cy="17" r="3"></circle>
          <circle cx="7" cy="7" r="3"></circle>
        </svg>
        <span class="address">example.com<span class="path">/docs/layout</span></span>
        <span class="zoom">${this.sampleZoom_}</span>
        <span class="progress"></span>
      </div>
    </div>
  </div>
  <div class="chips">
    <settings-pref-chip id="centeredLocationBar"
        pref-key="helium.browser.centered_location_bar" icon="align-center"
        label="$i18n{zeliumAddressCentered}" name="$i18n{centeredLocationBar}">
    </settings-pref-chip>
    <settings-pref-chip id="minimalLocationBar"
        pref-key="helium.browser.minimal_location_bar" icon="globe"
        label="$i18n{zeliumAddressMinimalUrl}"
        name="$i18n{minimalLocationBar}">
    </settings-pref-chip>
    <settings-pref-chip id="showProgressBar"
        pref-key="helium.browser.show_progress_bar" icon="loader"
        label="$i18n{zeliumAddressLoadingProgress}"
        name="$i18n{showProgressBar}">
    </settings-pref-chip>
    <settings-pref-chip id="showZoomIndicator"
        pref-key="helium.browser.show_zoom_indicator" icon="zoom-in"
        label="$i18n{zeliumAddressZoomIndicator}"
        name="$i18n{showZoomIndicator}">
    </settings-pref-chip>
  </div>
  <settings-toggle-button class="hr"
      pref-key="zelium.powerbar_compact"
      label="$i18n{zeliumPowerbarCompact}"
      sub-label="$i18n{zeliumPowerbarCompactDescription}">
  </settings-toggle-button>
</settings-section>

<settings-section page-title="$i18n{zeliumGroupWindow}">
  <div class="cr-row first">
    <div class="flex cr-padded-text">
      <div>$i18n{zeliumWindowCornerRadius}</div>
      <div class="cr-secondary-text">
        $i18n{zeliumWindowCornerRadiusDescription}
      </div>
    </div>
    <settings-dropdown-menu id="windowCornerRadius"
        label="$i18n{zeliumWindowCornerRadius}"
        pref-key="zelium.window_corner_radius"
        .menuOptions="${this.windowCornerRadiusOptions_}">
    </settings-dropdown-menu>
  </div>
  <slot name="window"></slot>
</settings-section>
<!--_html_template_end_-->`;
  // clang-format on
}
