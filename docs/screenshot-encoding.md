# Screenshots taken by extensions and tools

Patch `screenshot-encoding`, in `content/browser/devtools/protocol/page_handler.cc`.

`Page.captureScreenshot` of the DevTools protocol is how extensions with the `debugger` permission,
and tools that drive the browser, take a picture of a page. Chromium encoded it on the browser's UI
thread, so the whole window stood still for each one. The frames of a screencast, in the
same file, are encoded on the thread pool, and the patch does the same for a screenshot. The answer
is the same.

`chrome.tabs.captureVisibleTab()` already encodes off the UI thread.

Verified on 2026-12-27 on a desktop (Ryzen 5 9600X) with five screenshots of a Wikipedia article in
a 1440x900 window at scale 1.25, three runs each: the longest task of the UI thread went from 44 to
1.5 ms for PNG and from 7.5 to 1.4 ms for JPEG, and the picture took as long to arrive as before
(110 ms and 80 ms). In a 2560x1440 window a PNG had held the thread for 56 to 72 ms.
