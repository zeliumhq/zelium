# The back and forward swipe arrow

A sideways overscroll past the edge of a page, on a touchpad or a touchscreen, shows Chromium's
back or forward arrow over the page (`GestureNavSimple`,
`content/browser/web_contents/aura/gesture_nav_simple.cc`). The arrow comes in from the page's
edge: from the left for back, from the right for forward.

Patch `gesture-nav-bounds`, one call in `gesture_nav_simple.cc` and a unit test.

## What happened

The arrow is painted in a layer that clips it to the page, the affordance.
`GestureNavSimple::OnOverscrollModeChange()` gave that layer the bounds of the page's window,
`window->bounds()`, and added it to the parent of the window's layer, above the page.

Those two are in the same coordinates only while the window's layer is managed by its parent
window. On Linux and Windows the page is shown by `views::NativeViewHostAura`, which reparents the
page's window to the browser widget's window, turns that off (`SetLayerManagedByParent(false)`)
and puts the window's layer under the layer of the `NativeViewHost` view. That layer already sits
where the page is in the window, so the window's layer is at (0, 0) in it, while `window->bounds()`
stays relative to the widget. The affordance was moved by the page's offset in the window a second
time.

With the sidebar on the left, the arrow's clip began as far right of the page's left edge as the
page is from the window's, and the back arrow slid in from there, in the middle of the page,
instead of from its edge. Whatever is above the page moved the arrow down the same way.

## The change

The affordance takes the bounds of the window's layer, `window->layer()->bounds()`, which are in
the coordinates of the layer it is added to. Where the window's layer is managed by its parent
window, the layer's bounds are the window's, and nothing changes.

`GestureNavSimpleTest.AffordanceBoundsWithLayerNotManagedByParent`
(`gesture_nav_simple_unittest.cc`) sets the layers up as `NativeViewHostAura` does, with the page
284 DIP from the window's left edge and 40 DIP from its top, and checks that the affordance gets
the bounds of the page's layer, at (0, 0) in the host view's layer, and not the window's bounds.
