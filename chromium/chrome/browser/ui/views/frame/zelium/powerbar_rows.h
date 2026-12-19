// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_ROWS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_ROWS_H_

class LocationBarView;
class OmniboxPopupView;

namespace views {
class View;
}  // namespace views

// The suggestions' rows in the powerbar's card: what holds them there, lets
// them go and settles the card after they closed. Internal to the powerbar
// (powerbar.cc), besides the functions powerbar.h declares, see there and
// docs/powerbar.md.
namespace zelium {

class PowerbarPanel;

// The rows that are in the card of one powerbar, if any, and the card's
// height for them. The powerbar owns it and does what it answers: the card
// takes the rows' height now, or the powerbar settles a task later.
class PowerbarRows {
 public:
  enum class State {
    // No rows in the card.
    kNone,
    // The suggestions are open, their rows in the card under the field.
    kInCard,
    // The suggestions closed with the focus in the field, which is either
    // nothing matching what is typed (the rows go and the card gets the
    // field's height) or a press beside the panel that closed them before it
    // took the focus (the card fades out with them in it). Which one is known
    // a task later (Settle()); meanwhile rows still in the card are as last
    // painted and take no events, and the card keeps their height.
    kClosedPendingSettle,
  };

  // What the powerbar is to do after a change of its rows.
  enum class Followup {
    kNone,
    // Give the card the height of the rows in it now.
    kResize,
    // Settle() a task later.
    kSettle,
  };

  PowerbarRows();
  PowerbarRows(const PowerbarRows&) = delete;
  PowerbarRows& operator=(const PowerbarRows&) = delete;
  ~PowerbarRows();

  // The height of the open suggestions with the field, or 0: what the card
  // is high, at least the field's own height.
  int popup_height() const { return popup_height_; }

  // The suggestions' `rows` are to open: they go into `panel`'s card, under
  // the field, and are drawn with it, in its layer. See HoldPowerbarRows().
  void Hold(PowerbarPanel& panel, views::View& rows);

  // `rows` closed: they are no longer open in a card. False if they weren't,
  // and the powerbar has nothing to let go of. See ReleasePowerbarRows().
  static bool MarkClosed(views::View& rows);

  // The rows in `panel`'s card closed (MarkClosed()). While the powerbar
  // `stays`, with animations, they stay as last painted for Settle() to
  // decide on. Otherwise they go at once: the powerbar is closing, and its
  // card's copy has them (PowerbarPanel::FadeOutCopy()), or nothing fades.
  Followup Release(PowerbarPanel& panel, bool stays);

  // The suggestions are `height` high with the field, 0 when they closed.
  // They closed as the field lost the focus (`field_focused` false), a press
  // beside the panel, say, which closes the powerbar a task later: the card
  // keeps their height and fades out with them in it. They closed with the
  // focus still in the field: the card keeps their height until Settle(),
  // or gets the field's at once without animations, where nothing fades.
  Followup SetPopupHeight(int height, bool field_focused);

  // The powerbar stays, with the focus in the field, a task after the
  // suggestions closed or the focus came back: rows that closed go, and the
  // card is as high as what is left in it, in the same frame. Rows that
  // opened again since stay, and so does the card's height.
  Followup Settle(PowerbarPanel& panel);

  // The powerbar closed: every row leaves `panel`'s card (if there is one),
  // also rows that are somehow still open, which are then closed for the
  // suggestions too and open a window of their own next time.
  void Clear(PowerbarPanel* panel);

 private:
  // Takes the rows out of `panel`, unless they are open, or `even_open`.
  void Drop(PowerbarPanel& panel, bool even_open);

  State state_ = State::kNone;
  int popup_height_ = 0;
};

// Whether the suggestions of `location_bar` are rows the powerbar can hold in
// its card: an OmniboxPopupViewViews, which said so as it was made
// (OnPowerbarRowsCreated()). A WebUI popup (kWebUIOmniboxPopup and the like)
// isn't, and never opens in the card; its field gets no powerbar.
bool CanHoldPowerbarRows(LocationBarView& location_bar);

// zelium: `rows`, an OmniboxPopupViewViews, were made for `location_bar`
// (null in some tests): the suggestions the powerbar can hold in its card.
// Called by its constructor.
void OnPowerbarRowsCreated(LocationBarView* location_bar,
                           OmniboxPopupView& rows);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_ROWS_H_
