// hmt-raise: brings one window of a Mac app to the front by its window number, through
// Accessibility, so typing from Windows reaches the window picked there even when the app's
// windows are stacked exactly on top of each other (no title bar to click).
// hermit-guest-setup.sh builds it into /usr/local/hermit/libexec/hmt-raise.app, an applet that
// LaunchServices starts, so macOS keeps the Accessibility permission for hmt-raise itself.
// hermitd writes "<pid> <window number>" to ~/Library/Caches/Hermit/raise.req, opens the app
// and reads the first line of raise.out:
//   ok        the window is now the app's front window and the app is frontmost
//   noperm    Accessibility is off for hmt-raise (nothing is asked; hermitd shows a hint)
//   missed    no window of the app came to the front as that window
//   error ... a bad request or an unexpected failure
// It never waits for the user, and each Accessibility call gives up after 1 s.
ObjC.import('AppKit');
ObjC.import('ApplicationServices');
ObjC.import('CoreGraphics');

function run() {
    var dir = ObjC.unwrap($.NSHomeDirectory()) + '/Library/Caches/Hermit/', result;
    try { result = raise(dir); } catch (e) { result = 'error ' + String(e).replace(/\s+/g, ' '); }
    $(result + '\n').writeToFileAtomicallyEncodingError(dir + 'raise.out', true, $.NSUTF8StringEncoding, null);
}

// The app's normal windows (layer 0) on screen, front to back, by window number.
function appWindows(pid) {
    var list = ObjC.deepUnwrap(ObjC.castRefToObject($.CGWindowListCopyWindowInfo(1 | 16, 0))) || [];
    return list.filter(function (w) { return w.kCGWindowOwnerPID === pid && w.kCGWindowLayer === 0; })
               .map(function (w) { return w.kCGWindowNumber; });
}

function raise(dir) {
    var req = $.NSString.stringWithContentsOfFileEncodingError(dir + 'raise.req', $.NSUTF8StringEncoding, null);
    var a = (req && !req.isNil()) ? ObjC.unwrap(req).trim().split(/\s+/).map(Number) : [];
    var pid = a[0], wid = a[1];
    if (!(pid > 0 && wid > 0)) return 'error request';
    if (!$.AXIsProcessTrusted()) return 'noperm';
    var rank = appWindows(pid).indexOf(wid);
    if (rank < 0) return 'error no such window';
    var app = $.AXUIElementCreateApplication(pid);
    $.AXUIElementSetMessagingTimeout(app, 1);
    var ref = Ref();
    var err = $.AXUIElementCopyAttributeValue(app, $('AXWindows'), ref);
    if (err !== 0) return 'error AXWindows ' + err;
    var wins = ObjC.castRefToObject(ref[0]), n = Math.min(Number(wins.count), 50);
    var yes = $.NSNumber.numberWithBool(true);
    $.AXUIElementSetAttributeValue(app, $('AXFrontmost'), yes);
    // Accessibility lists an app's windows front to back like the window server, so the window at
    // the same place is tried first; the others follow until the window server shows it in front.
    var order = [rank];
    for (var i = 0; i < n; i++) if (i !== rank) order.push(i);
    for (var k = 0; k < order.length; k++) {
        if (order[k] >= n) continue;
        var w = ObjC.castObjectToRef(wins.objectAtIndex(order[k]));
        $.AXUIElementPerformAction(w, $('AXRaise'));
        $.AXUIElementSetAttributeValue(w, $('AXMain'), yes);
        for (var t = 0; t < 10; t++) {
            if (appWindows(pid)[0] === wid) return 'ok';
            delay(0.03);
        }
    }
    return 'missed';
}
