# Frozen tabs keep their WebSockets

Helium freezes background tabs (`InfiniteTabsFreezing`, its patch `infinite-tab-freezing`), and in
Chromium 159 a freeze closed every WebSocket of the page. A background tab with a chat, a live
dashboard, a shared editor or a game lost its connection and saw it as a network failure (code
1006). Zelium keeps the connection open while the tab is frozen.

Patch `frozen-websockets`, one line in `chrome/browser/chrome_content_browser_client.cc`, plus
the unit test that checked the old default. Taken on 2026-12-17 from a look at Ardia, another
browser on Helium's patches, which fixes the same thing differently (below).

## What happened

`FreezingPolicy` (`components/performance_manager/freezing/`) freezes a hidden tab that is not one
of the five most recently used. It spares a tab that is visible, plays or recently played audio,
uses WebRTC, holds a Web Lock, has notification permission, is on Memory Saver's list of sites to
keep active, or uses a lot of CPU. An open WebSocket is not among those reasons. A frozen tab is
unfrozen for 5 seconds every minute.

Blink treats a freeze like entering the back/forward cache. With `DisconnectWebSocketOnBFCache`
(stable), `DOMWebSocket::ContextLifecycleStateChanged(kFrozen)` fails the channel with "Page
entered Back-Forward Cache." The page learns about it at its next unfreeze. A page that reconnects
does it in that 5 second window and loses the new connection at the next freeze, every minute.

The renderer skips that close when it runs with `--disable-back-forward-cache-for-web-sockets`.
Chromium adds the switch to every renderer when the profile pref
`policy::policy_prefs::kBackForwardCacheForWebSocketsAllowed` is false, the pref behind the
enterprise policy `BackForwardCacheForWebSocketsAllowed`. Its default was true.

## The change

The pref is registered with false. A frozen page keeps its WebSockets open. Their events wait in
the page until it is unfrozen, and the page gets them then, at the latest a minute later, without a
reconnect. While a page has a WebSocket open, it can't go into the back/forward cache: going back
to it loads it again, as in Chrome before it let such pages in. Once the WebSocket is closed, the
page can go into the cache again. The policy still sets the pref.

Chrome's guard against a frozen page that keeps growing stays on: `FreezingPolicy` measures frozen
pages every minute (`MemoryMeasurementInFreezingPolicy`) and discards one whose memory grew by more
than 100 MB (`DiscardFrozenBrowsingInstancesWithGrowingPMF`). Messages that pile up for a frozen
page count toward that.

WebTransport is not covered: `WebTransport::ContextLifecycleStateChanged` closes its session at
every freeze, with no switch.

## Measured

On the buildbox, the dev build headless (`--ozone-platform=headless --window-size=1280,800`, a
size is needed or hidden tabs report themselves visible). A local server opens one WebSocket to a
tab and sends a message every 5 s. Then 7 more tabs open in front of it, and the server logs when
the connection ends. 220 s per run:

| Build | WebSocket |
| --- | --- |
| main | closed 18 s after the tab was hidden, code 1006 |
| main, `--disable-features=InfiniteTabsFreezing` | open until the browser quit |
| main, `--disable-back-forward-cache-for-web-sockets` | open until the browser quit, tab frozen and unfrozen every minute |
| with this patch | open until the browser quit, tab frozen and unfrozen every minute |

## Not done

Ardia's `chromium-freeze-spares-live-connections.patch` keeps a page with a WebSocket, a
WebTransport or a WebRTC connection from being frozen at all. To tell whether a page has one, it
reads the back/forward cache's sticky features. Those stay set after the connection closes, so
any page that ever opened a socket would never be frozen again. It also adds a header to
`content/public`. The pref keeps freezing for those pages and only keeps their sockets.
