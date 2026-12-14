// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview The template of 'settings-appearance-page' in zelium, in
 * place of Helium's appearance_page.html.ts. The page is a run of groups. The
 * first has the page's own name and so no heading of its own: the color mode
 * as three miniatures, and the theme. The layout page follows with its
 * groups, and takes the rows of this page that belong to its Tabs and Window
 * groups into its slots. Then come Toolbar, and Fonts and zoom.
 */

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAppearancePageElement} from './appearance_page.js';
import {getColorSchemeModeCards, onColorSchemeModeCardSelect} from './zelium_color_scheme_cards.js';

export function getHtml(this: SettingsAppearancePageElement) {
  return html`<!--_html_template_start_-->
<settings-section page-title="$i18n{appearancePageTitle}">
  ${this.showColorSchemeMode_() ? html`
    <settings-miniature-cards id="colorSchemeMode" columns="3"
        label="$i18n{colorSchemeMode}"
        .cards="${getColorSchemeModeCards(this.colorSchemeModeOptions_)}"
        selected="${
            this.colorSchemeModeOptions_
                .find(item => this.isSelectedColorSchemeMode_(item.value))
                ?.value ??
            ''}"
        @card-select="${onColorSchemeModeCardSelect}">
    </settings-miniature-cards>
  ` : ''}
  <div class="settings-row first" id="themeRow"
      ?hidden="${!this.pageVisibility_.setTheme}">
    <cr-link-row id="openTheme" class="first"
        ?hidden="${!this.pageVisibility_.setTheme}" label="$i18n{themes}"
        sub-label="${this.themeSublabel_}" @click="${this.onThemeClick_}"
        external>
    </cr-link-row>
<if expr="not is_linux">
    ${this.themeIdPref_?.value ? html`
      <div class="separator"></div>
      <cr-button id="useDefault" @click="${this.onUseDefaultClick_}"
          aria-label="$i18n{resetToDefaultTheme}">
        $i18n{resetToDefault}
      </cr-button>
    ` : ''}
</if>
<if expr="is_linux">
    <div class="settings-row continuation"
        ?hidden="${!this.showThemesSecondary_()}" id="themesSecondaryActions">
      <div class="separator"></div>
      ${this.showUseClassic_() ? html`
        <cr-button id="useDefault" @click="${this.onUseDefaultClick_}">
          $i18n{useClassicTheme}
        </cr-button>
      ` : ''}
      ${this.showUseGtk_() ? html`
        <cr-button id="useGtk" @click="${this.onUseGtkClick_}">
          $i18n{useGtkTheme}
        </cr-button>
      ` : ''}
      ${this.showUseQt_() ? html`
        <cr-button id="useQt" @click="${this.onUseQtClick_}">
          $i18n{useQtTheme}
        </cr-button>
      ` : ''}
    </div>
</if>
  </div>
</settings-section>

<settings-zelium-layout-page>
  ${this.showCtrlTabMru_ ? html`
    <settings-toggle-button slot="tabs" class="hr" id="ctrlTabMru"
        pref-key="browser.ctrl_tab_mru" label="$i18n{ctrlTabMru}">
    </settings-toggle-button>
  ` : ''}
  ${this.showHoverCardImagesOption_ ? html`
    <settings-toggle-button slot="tabs" class="hr" id="hoverCardImagesToggle"
        ?hidden="${!this.pageVisibility_.hoverCard}"
        @settings-boolean-control-change="${
            this.onHoverCardImagesSettingsBooleanControlChange_}"
        pref-key="browser.hovercard.image_previews_enabled"
        label="$i18n{showHoverCardImages}">
    </settings-toggle-button>
    <settings-toggle-button slot="tabs" class="hr"
        id="hoverCardMemoryUsageToggle"
        ?hidden="${!this.pageVisibility_.hoverCard}"
        @settings-boolean-control-change="${
            this.onHoverCardMemoryUsageSettingsBooleanControlChange_}"
        pref-key="browser.hovercard.memory_usage_enabled"
        label="$i18n{showHoverCardMemoryUsageStandalone}">
    </settings-toggle-button>
  ` : html`
    <settings-toggle-button slot="tabs" class="hr"
        id="hoverCardMemoryUsageToggle"
        ?hidden="${!this.pageVisibility_.hoverCard}"
        pref-key="browser.hovercard.memory_usage_enabled"
        label="$i18n{showHoverCardMemoryUsageStandalone}">
    </settings-toggle-button>
  `}

  <div slot="window" class="cr-row">
    <div class="flex cr-padded-text" aria-hidden="true">
      $i18n{sidePanelPosition}
    </div>
    <settings-dropdown-menu id="sidePanelPosition"
        label="$i18n{sidePanelPosition}"
        pref-key="side_panel.is_right_aligned"
        .menuOptions="${this.sidePanelAlignmentOptions_}">
    </settings-dropdown-menu>
  </div>
<if expr="is_macosx">
  ${this.showGlassEffectEnabled_ ? html`
    <div slot="window" class="cr-row hr">
      <div class="flex cr-padded-text" aria-hidden="true">
        $i18n{glassEffect}
      </div>
      <settings-dropdown-menu id="glassEffect" label="$i18n{glassEffect}"
          pref-key="glass_frame.enabled"
          .menuOptions="${this.glassEffectOptions_}"
          @settings-control-change="${
              this.onGlassFrameSettingsControlChange_}">
      </settings-dropdown-menu>
    </div>
  ` : ''}
</if>
  <settings-toggle-button slot="window" class="hr"
      ?hidden="${!this.showNativeFrameMaterialsOption_}"
      pref-key="helium.browser.native_frame_materials"
      label="$i18n{nativeFrameMaterials}"
      sub-label="$i18n{nativeFrameMaterialsDescription}">
  </settings-toggle-button>
</settings-zelium-layout-page>

<settings-section page-title="$i18n{zeliumGroupToolbar}">
  <div id="toolbarRow" class="settings-row first">
    <cr-link-row id="customizeToolbar" label="$i18n{customizeToolbar}"
        @click="${this.onCustomizeToolbarClick_}" external>
    </cr-link-row>
    ${this.showResetPinnedActionsButton_ ? html`
      <div class="separator"></div>
      <cr-button id="resetPinnedToolbarActions"
          @click="${this.onResetPinnedToolbarActionsClick_}"
          aria-label="$i18n{resetToolbarToDefault}">
        $i18n{resetToDefault}
      </cr-button>
    ` : ''}
  </div>
  <settings-toggle-button class="hr" elide-label
      ?hidden="${!this.pageVisibility_.homeButton}"
      pref-key="browser.show_home_button" label="$i18n{showHomeButton}"
      sub-label="${this.getShowHomeSubLabel_()}">
  </settings-toggle-button>
  ${this.showHomeButtonPref_?.value ? html`
    <div id="home-button-options" class="list-frame"
        ?hidden="${!this.pageVisibility_.homeButton}">
      <settings-radio-group pref-key="homepage_is_newtabpage">
        <controlled-radio-button class="list-item" name="true"
            pref-key="homepage_is_newtabpage" label="$i18n{homePageNtp}"
            no-extension-indicator>
        </controlled-radio-button>
        <controlled-radio-button id="custom-input" class="list-item"
            name="false" pref-key="homepage_is_newtabpage"
            no-extension-indicator>
          <!-- TODO(dbeam): this can show double indicators when both
               homepage and whether to use the NTP as the homepage are
               managed. -->
          <home-url-input id="customHomePage"
              .canTab="${!this.homepageIsNewTabPagePref_?.value}">
          </home-url-input>
        </controlled-radio-button>
        ${this.homepagePref_?.extensionId ? html`
          <extension-controlled-indicator
              extension-id="${this.homepagePref_.extensionId}"
              ?extension-can-be-disabled="${
                  !!this.homepagePref_?.extensionCanBeDisabled}"
              extension-name="${this.homepagePref_.controlledByName}"
              @disable-extension-click="${this.onDisableExtensionClick_}">
          </extension-controlled-indicator>
        ` : ''}
      </settings-radio-group>
    </div>
  ` : ''}
  ${!this.ntpSimplificationBookmarksBarEnabled_ ? html`
    <settings-toggle-button class="hr" id="showBookmarksBar"
        ?hidden="${!this.pageVisibility_.bookmarksBar}"
        pref-key="bookmark_bar.show_on_all_tabs"
        label="$i18n{showBookmarksBar}">
    </settings-toggle-button>
  ` : ''}
  ${this.ntpSimplificationBookmarksBarEnabled_ ? html`
    <div class="cr-row" ?hidden="${!this.pageVisibility_.bookmarksBar}">
      <div class="flex cr-padded-text" aria-hidden="true">
        $i18n{bookmarksBar}
      </div>
      <settings-dropdown-menu id="bookmarksBarVisibilityDropdown"
          label="$i18n{bookmarksBar}" pref-key="bookmark_bar.visibility_state"
          .menuOptions="${this.bookmarksBarOptions_}"
          @settings-control-change="${
              this.onBookmarksBarVisibilitySettingsControlChange_}">
      </settings-dropdown-menu>
    </div>
  ` : ''}
  <settings-toggle-button class="hr" id="showSavedTabGroups"
      pref-key="bookmark_bar.show_tab_groups"
      label="$i18n{showTabGroupsInBookmarksBar}"
      ?hidden="${this.showOrganizerPanelEnabled_}">
  </settings-toggle-button>
</settings-section>

<settings-section page-title="$i18n{zeliumGroupFonts}">
  <div class="cr-row first">
    <div class="flex cr-padded-text" aria-hidden="true">
      $i18n{fontSize}
    </div>
    <settings-dropdown-menu id="defaultFontSize" label="$i18n{fontSize}"
        pref-key="webkit.webprefs.default_font_size"
        .menuOptions="${this.fontSizeOptions_}">
    </settings-dropdown-menu>
  </div>
  <cr-link-row class="hr" id="customize-fonts-subpage-trigger"
      label="$i18n{customizeFonts}" @click="${this.onCustomizeFontsClick_}"
      role-description="$i18n{subpageArrowRoleDescription}">
  </cr-link-row>
  <div class="cr-row" ?hidden="${!this.pageVisibility_.pageZoom}">
    <div id="pageZoom" class="flex cr-padded-text" aria-hidden="true">
      $i18n{pageZoom}
    </div>
    <select id="zoomLevel" class="md-select" aria-labelledby="pageZoom"
        @change="${this.onZoomLevelChange_}">
      ${this.pageZoomLevels_.map(item => html`
        <option value="${item}"
            ?selected="${this.zoomValuesEqual_(item, this.defaultZoom_)}">
          ${this.formatZoom_(item)}%
        </option>
      `)}
    </select>
  </div>
</settings-section>
${this.showManagedThemeDialog_ ? html`
  <managed-dialog @close="${this.onManagedDialogClose_}"
      title="$i18n{themeManagedDialogTitle}"
      body="$i18n{themeManagedDialogBody}">
  </managed-dialog>
` : ''}
<!--_html_template_end_-->`;
}
