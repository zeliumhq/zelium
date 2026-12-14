# Autoscroll

A middle click on a page that can scroll leaves a round marker where the click was, and the page
scrolls towards the pointer, faster the farther the pointer is from the marker. The user asked for
it on 2026-12-12: "сделай автоскролл такой же как в фаерфоксе, это будет наш флаг в about:config".

It is Helium's flag `chrome://flags/#middle-click-autoscroll`, whose description now says it works
as in Firefox. It stays off by default on Linux, as Firefox's `general.autoScroll` is
(`browser/app/profile/firefox.js` sets it false on `UNIX_BUT_NOT_MAC`): there the middle button
pastes the primary selection. Helium turns it on by default on Windows only.

| | |
| --- | --- |
| Speed | Firefox's `Accelerate()`: nothing within 12 DIPs of the start on each axis, then `(d / 12)^1.5 - 1` pixels every 20 ms, so 375 px/s at 50 DIPs and 1150 px/s at 100. Chromium's curve was `0.04 d^2.2` px/s past a 15 px dead zone, slower near the start and faster far from it |
| Axes | only the ones something under the click can scroll along |
| Marker | Firefox's autoscroller: a 32 DIP disc of `rgba(249, 249, 250, 0.8)` with a 1 DIP `rgba(0, 0, 0, 0.4)` border and a 4 DIP shadow, with four chevrons, or two for a page that scrolls along one axis only. Kept inside the viewport |
| Pointer | stays an arrow. Chromium switched to panning cursors, which on Linux are the resize arrows |
| Ends on | any click; releasing the button after the pointer moved more than 10 DIPs from the start (a shorter press leaves it running); Escape; the page hiding |
| Starts not | on a link, in an editable field (the middle button pastes there), with Shift held, or where nothing can scroll, in which case the middle click stays a click |

How it is done (`chromium/third_party/blink/renderer/core/page/zelium_autoscroll.{h,cc}`, patch
`patches/zelium/tab-ux.patch`, the `autoscroll` patch until 2026-12-14):

- Blink's `AutoscrollController` still runs it, and the browser still scrolls with a fling of
  fixed velocity (`ui::FixedVelocityCurve`, 5000 DIPs a second per unit). `AutoscrollVelocity()`
  converts Firefox's steps into that velocity.
- The marker is a `FrameOverlay` on the local root of the frame the autoscroll started in, painted
  by `LocalFrameView` after the validation bubble. It sits in the root property tree state, so the
  page scrolls under it.
- Keys other than Escape are swallowed while it runs, as Firefox does. Chromium stopped on any
  key.

What differs from Firefox: a wheel turn does not end it (Chromium only ignores the wheel for
scrolling while autoscroll runs), and the marker is clipped by the page's edge instead of floating
over the browser window.
