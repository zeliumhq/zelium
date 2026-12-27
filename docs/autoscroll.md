# Autoscroll

A middle click on a page that can scroll leaves a round marker where the click was, and the page
scrolls towards the pointer, faster the farther the pointer is from the marker, as in Firefox
(since 2026-12-12).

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
- A new speed takes over at the last frame (patch `autoscroll-speed`, in
  `FlingController::ProcessGestureFlingStart()`). Chromium starts a new fling at the time of the
  event that changed the speed and drops what was left of the old one, so the page crept for as long
  as the pointer moved.
- The marker is a `FrameOverlay` on the local root of the frame the autoscroll started in, painted
  by `LocalFrameView` after the validation bubble. It sits in the root property tree state, so the
  page scrolls under it.
- Keys other than Escape are swallowed while it runs, as Firefox does. Chromium stopped on any
  key.
- The PDF viewer drags the document along with a held middle button on Linux
  (`PDFiumEngine::OnMouseMove`), which fought the autoscroll started by the same press. While
  the flag is on it leaves the middle button to the autoscroll (`ViewerImplementsPanning()` in
  `pdf/pdfium/pdfium_engine.cc`), as it already did on Windows.

What differs from Firefox: a wheel turn does not end it (Chromium only ignores the wheel for
scrolling while autoscroll runs), and the marker is clipped by the page's edge instead of floating
over the browser window.

Verified on 2026-12-27 on a desktop at 60 Hz, with the pointer moving by one DIP every 8 ms around
60 DIPs from the start for two seconds, ten runs on each of two pages. Firefox's speed there makes
about 1050 px. A plain page of product cards scrolled 257 to 361 px before the change and 1040 to
1053 px after it, a recorded shop's results page 324 to 547 px before and 1037 to 1053 px after. A
pointer that rests was right before too.
