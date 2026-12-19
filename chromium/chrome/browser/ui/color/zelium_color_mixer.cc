// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/color/zelium_color_mixer.h"

#include <utility>

#include "chrome/browser/ui/color/chrome_color_id.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"
#include "ui/color/color_transform.h"
#include "ui/gfx/color_utils.h"

namespace {

// Zen's default theme with no space gradient (zen-theme.css):
// --zen-main-browser-background, --toolbar-text-color over it and
// --zen-urlbar-background without the accent's few percent.
constexpr SkColor kZenSurfaceDark = SkColorSetRGB(0x1B, 0x1B, 0x1B);
constexpr SkColor kZenSurfaceLight = SkColorSetRGB(0xEB, 0xEB, 0xEB);
constexpr SkColor kZenTextDark = SkColorSetRGB(0xD1, 0xD1, 0xD1);
constexpr SkColor kZenTextLight = SkColorSetRGB(0x2F, 0x2F, 0x2F);
constexpr SkColor kZenFieldDark = SkColorSetRGB(0x18, 0x18, 0x18);
constexpr SkColor kZenFieldLight = SkColorSetRGB(0xF4, 0xF4, 0xF4);

// Zen's floating URL bar and its results (zen-omnibox.css, zen-tokens.css):
// --zen-urlbar-background-base, and over it --zen-branding-bg-reverse at 5%
// under the pointer and 10% where Zen presses a button (a selected row, a
// field). Text is white or black at 80% as in the strip, dimmed at 55%.
constexpr SkColor kZenUrlbarDark = SkColorSetRGB(0x1A, 0x1A, 0x1A);
constexpr SkColor kZenUrlbarLight = SK_ColorWHITE;
constexpr SkColor kZenReverseDark = SkColorSetRGB(0xE2, 0xE2, 0xE2);
constexpr SkColor kZenReverseLight = SkColorSetRGB(0x10, 0x10, 0x10);
constexpr SkAlpha kZenHoverAlpha = 0x0D;
constexpr SkAlpha kZenPressedAlpha = 0x1A;
constexpr SkAlpha kZenTextAlpha = 0xCC;
constexpr SkAlpha kZenDimmedTextAlpha = 0x8C;

// Sonora's palette for its menus, from its crates/ui/src/theme.rs: `popover` and
// `popover_foreground`, `border`, `secondary_hover` under the pointer,
// `secondary_active` on a marked row and `muted_foreground` for what is
// disabled or secondary. See docs/menus.md.
struct MenuPalette {
  SkColor background;
  SkColor foreground;
  SkColor border;
  SkColor hover;
  SkColor marked;
  SkColor muted;
};
constexpr MenuPalette kSonoraMenuDark = {
    .background = SkColorSetRGB(0x14, 0x14, 0x14),
    .foreground = SkColorSetRGB(0xFA, 0xFA, 0xFA),
    .border = SkColorSetARGB(0x66, 0x50, 0x50, 0x50),
    .hover = SkColorSetARGB(0x66, 0x36, 0x36, 0x36),
    .marked = SkColorSetARGB(0x66, 0x4D, 0x4D, 0x4D),
    .muted = SkColorSetRGB(0x91, 0x91, 0x91),
};
constexpr MenuPalette kSonoraMenuLight = {
    .background = SK_ColorWHITE,
    .foreground = SkColorSetRGB(0x17, 0x17, 0x17),
    .border = SkColorSetARGB(0x66, 0x9B, 0x9B, 0x9B),
    .hover = SkColorSetARGB(0x66, 0xD5, 0xD5, 0xD5),
    .marked = SkColorSetARGB(0x66, 0xB7, 0xB7, 0xB7),
    .muted = SkColorSetRGB(0x5E, 0x5E, 0x5E),
};

// The controls of zelium's settings pages, from zelium_tokens.css: the primary
// button and the checked switch in `primary` with `primary_foreground` on it,
// the secondary button in `secondary`, an outline button's edge in `input`,
// the switch's track and thumb while off, and `ring` for the focus ring.
// Bubbles put them on a menu's card (docs/bubbles.md).
struct ControlPalette {
  SkColor foreground;
  SkColor primary;
  SkColor primary_foreground;
  SkColor secondary;
  SkColor input;
  SkColor switch_track_off;
  SkColor switch_thumb_off;
  SkColor ring;
};
constexpr ControlPalette kControlsDark = {
    .foreground = SkColorSetRGB(0xE6, 0xE6, 0xE6),
    .primary = SkColorSetRGB(0xE6, 0xE6, 0xE6),
    .primary_foreground = SkColorSetRGB(0x16, 0x16, 0x16),
    .secondary = SkColorSetRGB(0x26, 0x26, 0x26),
    .input = SkColorSetRGB(0x34, 0x34, 0x34),
    .switch_track_off = SkColorSetRGB(0x3A, 0x3A, 0x3A),
    .switch_thumb_off = SkColorSetRGB(0xE6, 0xE6, 0xE6),
    .ring = SkColorSetA(SK_ColorWHITE, 0x33),
};
constexpr ControlPalette kControlsLight = {
    .foreground = SkColorSetRGB(0x17, 0x17, 0x17),
    .primary = SkColorSetRGB(0x17, 0x17, 0x17),
    .primary_foreground = SkColorSetRGB(0xFA, 0xFA, 0xFA),
    .secondary = SkColorSetRGB(0xF4, 0xF4, 0xF4),
    .input = SkColorSetRGB(0xE2, 0xE2, 0xE2),
    .switch_track_off = SkColorSetRGB(0xE3, 0xE3, 0xE3),
    .switch_thumb_off = SK_ColorWHITE,
    .ring = SkColorSetA(SK_ColorBLACK, 0x24),
};

}  // namespace

void AddZeliumColorMixer(ui::ColorProvider* provider,
                         const ui::ColorProviderKey& key) {
  ui::ColorMixer& mixer = provider->AddMixer();

  // The surface is the header colour of the theme: neutral with Helium's
  // grey theme, tinted with a theme colour. The cards on it take the base
  // colour, white in light themes. Helium paints both the frame and the
  // toolbar with the base colour, so neither can be taken from those. An
  // extension theme keeps its own frame and toolbar; a desktop (GTK, Qt)
  // theme often has the two alike and gets the header and the base.
  const bool extension_theme =
      key.custom_theme &&
      key.custom_theme->get_theme_type() ==
          ui::ColorProviderKey::ThemeInitializerSupplier::ThemeType::kExtension;
  const ui::ColorId surface =
      extension_theme ? ui::kColorFrameActive : ui::kColorSysHeader;
  const ui::ColorId card = extension_theme
                               ? static_cast<ui::ColorId>(kColorToolbar)
                               : static_cast<ui::ColorId>(ui::kColorSysBase);
  mixer[kColorZeliumSidebar] = {surface};
  mixer[kColorZeliumSidebarCard] = {card};

  // With zelium's own theme, the grey one, which a new profile and an
  // incognito window have, zelium takes Zen's default theme: the surface is
  // Zen's browser background, the text white or black at 80% over it, the
  // address field Zen's URL bar. See docs/tab-rows.md. The baseline is
  // Helium's grey theme as it was, without any of this, and so is every theme
  // the user picked (an extension theme, GTK or Qt, a colour of their own).
  // See docs/themes.md.
  const bool zen_theme =
      !key.custom_theme &&
      key.system_theme == ui::SystemTheme::kDefault &&
      key.user_color_source ==
          ui::ColorProviderKey::UserColorSource::kGrayscale &&
      key.forced_colors == ui::ColorProviderKey::ForcedColors::kNone &&
      key.contrast_mode == ui::ColorProviderKey::ContrastMode::kNormal;
  const bool dark_mode =
      key.color_mode == ui::ColorProviderKey::ColorMode::kDark;
  if (zen_theme) {
    mixer[kColorZeliumSidebar] = {dark_mode ? kZenSurfaceDark
                                            : kZenSurfaceLight};
    const SkColor text = dark_mode ? kZenTextDark : kZenTextLight;
    mixer[kColorTabForegroundActiveFrameActive] = {text};
    mixer[kColorTabForegroundActiveFrameInactive] = {text};
    mixer[kColorTabForegroundInactiveFrameActive] = {text};
    mixer[kColorTabForegroundInactiveFrameInactive] = {text};
  }

  // The rest goes by how dark the card or the surface is, not by the colour
  // mode: an extension theme may be dark in light mode.
  const auto for_card = [](ui::ColorTransform dark, ui::ColorTransform light) {
    return ui::SelectBasedOnDarkInput(kColorZeliumSidebarCard, std::move(dark),
                                      std::move(light));
  };
  const auto for_surface = [](ui::ColorTransform dark,
                              ui::ColorTransform light) {
    return ui::SelectBasedOnDarkInput(kColorZeliumSidebar, std::move(dark),
                                      std::move(light));
  };
  // Zen's fills of a tab row, flat, over the surface (docs/tab-rows.md):
  // under the pointer the text colour at 7%, active white at 17% on a dark
  // surface (measured on a screenshot of Zen) and at 80% on a light one.
  mixer[kColorZeliumSidebarHover] =
      for_surface(SkColorSetA(SK_ColorWHITE, 0x12),
                  SkColorSetA(SK_ColorBLACK, 0x12));
  mixer[kColorZeliumSidebarSelected] =
      for_surface(SkColorSetA(SK_ColorWHITE, 0x2B),
                  SkColorSetA(SK_ColorWHITE, 0xCC));
  // The address field: between the surface and a card, Zen's URL bar in its
  // theme.
  mixer[kColorZeliumSidebarField] = for_card(
      ui::AlphaBlend(kColorZeliumSidebarCard, kColorZeliumSidebar, 0x73),
      ui::AlphaBlend(kColorZeliumSidebarCard, kColorZeliumSidebar, 0x9E));
  if (zen_theme) {
    mixer[kColorZeliumSidebarField] = {dark_mode ? kZenFieldDark
                                                 : kZenFieldLight};

    // The powerbar's card and the dropdown of the address field are Zen's
    // floating URL bar, with the field in it a step lighter (darker in
    // light mode) and the rows washed as Zen's (docs/powerbar.md). Another
    // theme keeps Chromium's omnibox colours, which follow it.
    const SkColor urlbar = dark_mode ? kZenUrlbarDark : kZenUrlbarLight;
    const SkColor reverse = dark_mode ? kZenReverseDark : kZenReverseLight;
    const auto over_urlbar = [&](SkColor color, SkAlpha alpha) {
      return color_utils::AlphaBlend(color, urlbar, alpha);
    };
    const SkColor urlbar_text = over_urlbar(
        dark_mode ? SK_ColorWHITE : SK_ColorBLACK, kZenTextAlpha);
    const SkColor urlbar_dimmed = over_urlbar(
        dark_mode ? SK_ColorWHITE : SK_ColorBLACK, kZenDimmedTextAlpha);
    mixer[kColorOmniboxResultsBackground] = {urlbar};
    mixer[kColorOmniboxResultsBackgroundHovered] = {
        over_urlbar(reverse, kZenHoverAlpha)};
    mixer[kColorOmniboxResultsBackgroundSelected] = {
        over_urlbar(reverse, kZenPressedAlpha)};
    mixer[kColorLocationBarBackground] = {over_urlbar(reverse, kZenHoverAlpha)};
    mixer[kColorLocationBarBackgroundHovered] = {
        over_urlbar(reverse, kZenPressedAlpha)};
    mixer[kColorOmniboxText] = {urlbar_text};
    mixer[kColorOmniboxResultsTextSelected] = {urlbar_text};
    mixer[kColorOmniboxTextDimmed] = {urlbar_dimmed};
    mixer[kColorOmniboxResultsTextDimmed] = {urlbar_dimmed};
    mixer[kColorOmniboxResultsTextDimmedSelected] = {urlbar_dimmed};
    mixer[kColorOmniboxResultsIcon] = {urlbar_dimmed};
    mixer[kColorOmniboxResultsIconSelected] = {urlbar_text};

    // Menus take Sonora's colours. Another theme keeps Chromium's, which
    // follow it.
    const MenuPalette& menu = dark_mode ? kSonoraMenuDark : kSonoraMenuLight;
    mixer[ui::kColorMenuBackground] = {menu.background};
    mixer[ui::kColorMenuBorder] = {menu.border};
    mixer[ui::kColorMenuSeparator] = {menu.border};
    mixer[ui::kColorMenuItemBackgroundSelected] = {menu.hover};
    mixer[ui::kColorMenuItemBackgroundHighlighted] = {menu.marked};
    mixer[ui::kColorMenuItemForeground] = {menu.foreground};
    mixer[ui::kColorMenuItemForegroundHighlighted] = {menu.foreground};
    mixer[ui::kColorMenuItemForegroundSelected] = {menu.foreground};
    mixer[ui::kColorMenuItemForegroundDisabled] = {menu.muted};
    mixer[ui::kColorMenuItemForegroundSecondary] = {menu.muted};
    mixer[ui::kColorMenuIcon] = {menu.foreground};
    mixer[ui::kColorMenuIconDisabled] = {menu.muted};

    // Bubbles and dialogs are a menu's card, its fill with its hairline round
    // the edge, and their rows wash as a menu's do. The hairline is drawn
    // outside the card, over whatever is behind the bubble, so it takes the
    // colour the menu's translucent one has over the card. Separators inside
    // take it too.
    const SkColor hairline =
        color_utils::GetResultingPaintColor(menu.border, menu.background);
    mixer[ui::kColorBubbleBackground] = {menu.background};
    mixer[ui::kColorDialogBackground] = {menu.background};
    mixer[ui::kColorBubbleBorder] = {hairline};
    mixer[ui::kColorBubbleFooterBackground] = {menu.background};
    mixer[ui::kColorBubbleFooterBorder] = {hairline};
    mixer[ui::kColorSeparator] = {hairline};
    mixer[kColorHoverButtonBackgroundHovered] = {menu.hover};

    // On the card, the controls of the settings pages: an outline button with
    // the card behind it, a secondary one, a primary one in the text's colour,
    // the switch, the focus ring and links in the text's colour, as settings
    // draws them, where Chromium tints them all with the theme's accent. A
    // disabled primary or secondary button keeps the secondary fill under its
    // dimmed text, since Chromium draws neither with an edge.
    const ControlPalette& control = dark_mode ? kControlsDark : kControlsLight;
    const auto half_over_card = [&menu](SkColor color) {
      return color_utils::AlphaBlend(color, menu.background, SkAlpha{0x80});
    };
    mixer[ui::kColorButtonBackground] = {menu.background};
    mixer[ui::kColorButtonBorder] = {control.input};
    mixer[ui::kColorButtonBorderDisabled] = {half_over_card(control.input)};
    mixer[ui::kColorButtonForeground] = {control.foreground};
    mixer[ui::kColorButtonForegroundDisabled] = {
        half_over_card(control.foreground)};
    mixer[ui::kColorButtonBackgroundProminent] = {control.primary};
    mixer[ui::kColorButtonBackgroundProminentFocused] = {control.primary};
    mixer[ui::kColorButtonBackgroundProminentDisabled] = {control.secondary};
    mixer[ui::kColorButtonForegroundProminent] = {control.primary_foreground};
    mixer[ui::kColorButtonBackgroundTonal] = {control.secondary};
    mixer[ui::kColorButtonBackgroundTonalFocused] = {control.secondary};
    mixer[ui::kColorButtonBackgroundTonalDisabled] = {control.secondary};
    mixer[ui::kColorButtonForegroundTonal] = {control.foreground};
    mixer[ui::kColorToggleButtonTrackOn] = {control.primary};
    mixer[ui::kColorToggleButtonThumbOn] = {control.primary_foreground};
    mixer[ui::kColorToggleButtonThumbOnHover] = {control.primary_foreground};
    mixer[ui::kColorToggleButtonTrackOff] = {control.switch_track_off};
    mixer[ui::kColorToggleButtonThumbOff] = {control.switch_thumb_off};
    mixer[ui::kColorToggleButtonTrackOnDisabled] = {
        half_over_card(control.primary)};
    mixer[ui::kColorToggleButtonThumbOnDisabled] = {
        half_over_card(control.primary_foreground)};
    mixer[ui::kColorToggleButtonTrackOffDisabled] = {
        half_over_card(control.switch_track_off)};
    mixer[ui::kColorToggleButtonThumbOffDisabled] = {
        half_over_card(control.switch_thumb_off)};
    mixer[ui::kColorToggleButtonShadow] = {SK_ColorTRANSPARENT};
    mixer[ui::kColorFocusableBorderFocused] = {control.ring};
    mixer[ui::kColorLinkForeground] = {control.foreground};
    mixer[ui::kColorLinkForegroundPressed] = {control.foreground};
    mixer[ui::kColorLinkForegroundOnBubbleFooter] = {control.foreground};
    mixer[ui::kColorLinkForegroundPressedOnBubbleFooter] = {control.foreground};

    // A tooltip is a small card of the settings' secondary fill with the
    // text's colour and a bubble's hairline, dark in the dark theme, where
    // Chromium's was the desktop's and often white (docs/bubbles.md).
    mixer[ui::kColorTooltipBackground] = {control.secondary};
    mixer[ui::kColorTooltipForeground] = {control.foreground};
  }

  // The pin of a pinned extension in the extensions menu is drawn in the
  // text's colour, a step over the menu's other icons; one that isn't pinned
  // is muted (docs/extensions-menu.md). Every theme takes this, as the glyph
  // is zelium's on every theme: in zen_theme alone, Helium's grey theme and
  // the themes the user picks kept Chromium's Google blue for it. The colour
  // is the theme's own text, so nothing of Zen's comes with it
  // (docs/themes.md).
  mixer[kColorExtensionMenuPinButtonIcon] = {ui::kColorLabelForeground};
  mixer[kColorExtensionMenuPinButtonIconDisabled] = {
      kColorExtensionMenuIconDisabled};

  // The page: a hairline around it and a soft shadow under it.
  mixer[kColorZeliumPageOutline] = for_surface(
      SkColorSetA(SK_ColorBLACK, 0x66), SkColorSetA(SK_ColorBLACK, 0x14));
  mixer[kColorZeliumPageShadow] = for_surface(
      SkColorSetA(SK_ColorBLACK, 0x59), SkColorSetA(SK_ColorBLACK, 0x1A));
  // The strip as a card over the page in compact mode: what is under it is
  // the page, of any colour, so the shadow is stronger than the page's own.
  mixer[kColorZeliumFloatingStripShadow] = for_surface(
      SkColorSetA(SK_ColorBLACK, 0x80), SkColorSetA(SK_ColorBLACK, 0x40));
}
