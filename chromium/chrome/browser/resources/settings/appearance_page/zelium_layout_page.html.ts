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
  <settings-toggle-button class="hr" id="compactMode"
      pref-key="zelium.sidebar_hidden" label="$i18n{browserZenMode}"
      sub-label="$i18n{zeliumCompactModeDescription}"
      ?disabled="${!this.hasCompactMode_()}">
  </settings-toggle-button>
  <div class="cr-row" id="sidebarHideRow">
    <div class="flex cr-padded-text">
      <div>$i18n{zeliumHideSidebar}</div>
      <div class="cr-secondary-text">$i18n{zeliumHideSidebarDescription}</div>
    </div>
    <settings-dropdown-menu id="sidebarHide" label="$i18n{zeliumHideSidebar}"
        pref-key="zelium.sidebar_hide"
        .menuOptions="${this.hideModeOptions_}">
    </settings-dropdown-menu>
  </div>
  <div class="cr-row" id="topBarHideRow">
    <div class="flex cr-padded-text">
      <div>$i18n{zeliumHideTopBar}</div>
      <div class="cr-secondary-text">$i18n{zeliumHideTopBarDescription}</div>
    </div>
    <settings-dropdown-menu id="topBarHide" label="$i18n{zeliumHideTopBar}"
        pref-key="zelium.top_bar_hide"
        .menuOptions="${this.hideModeOptions_}"
        ?disabled="${!this.hasTopBar_()}">
    </settings-dropdown-menu>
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
    <settings-pref-segments id="tabRowStyle" label="$i18n{zeliumTabHeight}"
        pref-key="zelium.tab_row_style"
        .options="${this.tabRowStyleOptions_}">
    </settings-pref-segments>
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
    <settings-pref-chip id="centeredAddressBar"
        pref-key="zelium.centered_address_bar" icon="center-bar"
        label="$i18n{zeliumAddressCenteredBar}"
        name="$i18n{zeliumAddressCenteredBarName}"
        description="$i18n{zeliumAddressCenteredBarDescription}"
        ?disabled="${!this.hasTopBar_()}">
    </settings-pref-chip>
    <settings-pref-chip id="centeredLocationBar"
        pref-key="helium.browser.centered_location_bar" icon="align-center"
        label="$i18n{zeliumAddressCentered}"
        name="$i18n{zeliumAddressCenteredName}">
    </settings-pref-chip>
  </div>
  <div class="chips">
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
  <settings-toggle-button class="hr"
      pref-key="zelium.powerbar_classic"
      label="$i18n{zeliumPowerbarClassic}"
      sub-label="$i18n{zeliumPowerbarClassicDescription}">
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
  <div class="cr-row" id="cornerStyleRow">
    <div class="flex cr-padded-text">
      <div>$i18n{zeliumCornerStyle}</div>
      <div class="cr-secondary-text">$i18n{zeliumCornerStyleDescription}</div>
    </div>
    <settings-pref-segments id="cornerStyle" label="$i18n{zeliumCornerStyle}"
        pref-key="zelium.corner_style"
        .options="${this.cornerStyleOptions_}">
    </settings-pref-segments>
  </div>
  <div class="cr-row" id="glassPresetRow">
    <div class="flex cr-padded-text">
      <div>$i18n{zeliumGlass}</div>
      <div class="cr-secondary-text">$i18n{zeliumGlassDescription}</div>
    </div>
    <settings-pref-segments id="glassPreset" label="$i18n{zeliumGlass}"
        pref-key="zelium.glass_preset"
        .options="${this.glassPresetOptions_}"
        .enabledPref="${this.glassEnabledPref_}">
    </settings-pref-segments>
  </div>
  ${this.glassEnabledPref_?.value ? html`
    <div class="cr-row continuation" id="glassWindowRow">
      <div class="flex cr-padded-text">
        <div>$i18n{zeliumGlassWindow}</div>
        <div class="cr-secondary-text">$i18n{zeliumGlassWindowDescription}</div>
      </div>
      <settings-pref-segments id="glassWindow" label="$i18n{zeliumGlassWindow}"
          pref-key="zelium.glass_window_blur"
          .options="${this.glassWindowBlurOptions_}"
          .enabledPref="${this.glassWindowPref_}">
      </settings-pref-segments>
    </div>
    ${this.glassWindowPref_?.value ? html`
      <div class="cr-row continuation" id="glassWindowOpacityRow">
        <div class="flex cr-padded-text">
          <div>$i18n{zeliumGlassWindowOpacity}</div>
          <div class="cr-secondary-text">
            $i18n{zeliumGlassWindowOpacityDescription}
          </div>
        </div>
        <settings-slider id="glassWindowOpacity"
            pref-key="zelium.glass_window_opacity"
            .ticks="${this.glassWindowOpacityTicks_}"
            label-aria="$i18n{zeliumGlassWindowOpacity}"
            label-min="$i18n{zeliumGlassWindowOpacityClear}"
            label-max="$i18n{zeliumGlassWindowOpacityTinted}">
        </settings-slider>
      </div>
    ` : ''}
    <settings-toggle-button class="continuation" id="glassLowGpu"
        pref-key="zelium.glass_low_gpu" label="$i18n{zeliumGlassLowGpu}"
        sub-label="$i18n{zeliumGlassLowGpuDescription}">
    </settings-toggle-button>
  ` : ''}
  <slot name="window"></slot>
</settings-section>
<!--_html_template_end_-->`;
  // clang-format on
}
