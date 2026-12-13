// hmt-raise: brings one window of a Mac app to the front by its window number, through
// Accessibility, so typing from Windows reaches the window picked there even when the app's
// windows are stacked exactly on top of each other (no title bar to click).
// hermit-guest-setup.sh builds it into /usr/local/hermit/libexec/hmt-raise.app, an applet that
// LaunchServices starts, so macOS keeps the Accessibility permission for hmt-raise itself.
// hermitd, as root, writes "<pid> <window number> <nonce>" to /var/run/hermit/raise.req, opens the
// app and reads the first line of ~/Library/Caches/Hermit/raise.out, "<nonce> <answer>" (the nonce
// is new per request, so hermitd never takes an older run's answer for this one). Only root can
// write the request (L-4.1/L-9.1): a request folder or file that is not root's, or that group or
// others can write, is refused, so no other process of the user can make it raise or close a window. "<pid> <window number> <nonce> close"
// (L-604, Close with no visible title spot) raises that window the same way, then presses its
// close button.
//   ok        the window is now the app's front window and the app is frontmost (close: and its
//             close button was pressed; a "save changes" sheet may still keep it open)
//   noperm    Accessibility is off for hmt-raise (nothing is asked; hermitd shows a hint)
//   missed    no window of the app came to the front as that window
//   error ... a bad or stale request (older than 4 s), or an unexpected failure
// It never waits for the user, each Accessibility call gives up after 1 s, and it tries at most 5
// windows and none after 4 s from the request, so it answers within hermitd's 8 s wait.
ObjC.import('AppKit');
ObjC.import('ApplicationServices');
ObjC.import('CoreGraphics');

var reqDir = '/var/run/hermit/';

function run() {
    var dir = ObjC.unwrap($.NSHomeDirectory()) + '/Library/Caches/Hermit/', req = {nonce: ''}, result;
    try { result = raise(reqDir, req); } catch (e) { result = 'error ' + String(e).replace(/\s+/g, ' '); }
    $((req.nonce ? req.nonce + ' ' + result : result) + '\n').writeToFileAtomicallyEncodingError(dir + 'raise.out', true, $.NSUTF8StringEncoding, null);
}

// The app's normal windows (layer 0) on screen, front to back, by window number.
function appWindows(pid) {
    var list = ObjC.deepUnwrap(ObjC.castRefToObject($.CGWindowListCopyWindowInfo(1 | 16, 0))) || [];
    return list.filter(function (w) { return w.kCGWindowOwnerPID === pid && w.kCGWindowLayer === 0; })
               .map(function (w) { return w.kCGWindowNumber; });
}

// Window wid's bounds on screen ({X, Y, Width, Height}, top-left origin as Accessibility's).
function cgBounds(pid, wid) {
    var list = ObjC.deepUnwrap(ObjC.castRefToObject($.CGWindowListCopyWindowInfo(1 | 16, 0))) || [];
    var w = list.filter(function (w) { return w.kCGWindowOwnerPID === pid && w.kCGWindowNumber === wid; })[0];
    return w && w.kCGWindowBounds;
}

// JXA hands Accessibility objects back either as Ref or as ObjC object depending on the call;
// try the value as it is, then converted (the error text reaches window-stream.log once).
function both(x, cast, f) {
    try { return f(x); } catch (e) { return f(cast(x)); }
}

// True when path is a plain file or folder (type; links are not followed) that root owns and only
// root can write.
function rootOnly(path, type) {
    var a = ObjC.deepUnwrap($.NSFileManager.defaultManager.attributesOfItemAtPathError(path, null));
    return !!a && a.NSFileType === type && a.NSFileOwnerAccountID === 0 && (a.NSFilePosixPermissions & 0o022) === 0;
}

function raise(dir, out) {
    var path = dir + 'raise.req';
    if (!(rootOnly(reqDir, 'NSFileTypeDirectory') && rootOnly(path, 'NSFileTypeRegular'))) return 'error request not root-only';
    var req = $.NSString.stringWithContentsOfFileEncodingError(path, $.NSUTF8StringEncoding, null);
    var a = (req && !req.isNil()) ? ObjC.unwrap(req).trim().split(/\s+/) : [];
    var pid = Number(a[0]), wid = Number(a[1]), close = a[3] === 'close';
    if (!/^[0-9a-f]{32}$/.test(a[2] || '')) return 'error request';
    out.nonce = a[2];
    if (!(pid > 0 && wid > 0)) return 'error request';
    if (!$.AXIsProcessTrusted()) return 'noperm';
    // hermitd waits 8 s; an older request (a slow first start, or the warm-up start after setup)
    // is no longer what the user picked, so nothing is raised. Each window try can take 2.3 s.
    var attrs = $.NSFileManager.defaultManager.attributesOfItemAtPathError(path, null);
    if (!attrs || attrs.isNil()) return 'error stale request';
    var age = function () { return -attrs.fileModificationDate.timeIntervalSinceNow; };
    if (age() > 4) return 'error stale request';
    var rank = appWindows(pid).indexOf(wid);
    if (rank < 0) return 'error no such window';
    var app = $.AXUIElementCreateApplication(pid);
    $.AXUIElementSetMessagingTimeout(app, 1);
    var ref = Ref();
    // Attribute and action names must be NSStrings: a JS string gives kAXErrorIllegalArgument.
    var err = $.AXUIElementCopyAttributeValue(app, $('AXWindows'), ref);
    if (err !== 0) return 'error AXWindows ' + err;
    // The window list comes back as a JS array (seen on Tahoe) or as an NSArray (or a Ref to one):
    // a JS array of the elements either way.
    var wins = both(ref[0], ObjC.castRefToObject, function (x) {
        if (Array.isArray(x)) return x;
        if (typeof x.objectAtIndex !== 'function') throw new Error('AXWindows is not a list');
        var list = [];
        for (var j = 0; j < Number(x.count); j++) list.push(x.objectAtIndex(j));
        return list;
    });
    var n = Math.min(wins.length, 50);
    var yes = $.NSNumber.numberWithBool(true);
    $.AXUIElementSetAttributeValue(app, $('AXFrontmost'), yes);
    // Accessibility lists an app's windows front to back like the window server, so the window at
    // the same place is tried first; the others follow until the window server shows it in front.
    var order = [rank];
    for (var i = 0; i < n; i++) if (i !== rank) order.push(i);
    for (var k = 0; k < order.length && k < 5; k++) {
        if (age() > 4) break;
        if (order[k] >= n) continue;
        var before = appWindows(pid)[0];
        var e = both(wins[order[k]], ObjC.castObjectToRef, function (w) {
            var r = $.AXUIElementPerformAction(w, $('AXRaise'));
            $.AXUIElementSetAttributeValue(w, $('AXMain'), yes);
            return r;
        });
        if (e !== 0 && k === 0) return 'error AXRaise ' + e;
        for (var t = 0; t < 10; t++) {
            if (appWindows(pid)[0] !== wid) { delay(0.03); continue; }
            if (!close) return 'ok';
            // Close only after this try's raise brought the window to the front, or when it was the
            // first try and the window was in front already.
            if (before !== wid || order[k] === 0) return closeFront(app, pid, wid);
            break;
        }
    }
    return 'missed';
}

// L-9.2: a slow AXRaise of an earlier try can land late and bring wid to the front while another
// element was raised last, so the press goes to the app's main window, and only while wid is in
// front and that window's position and size are wid's; otherwise 'missed' (hermitd falls back).
// shortcut: windows stacked exactly have equal bounds, so this cannot tell them apart; the main
// window is then trusted to be the one the window server shows in front.
function closeFront(app, pid, wid) {
    var ref = Ref(), b = cgBounds(pid, wid);
    if (!b || $.AXUIElementCopyAttributeValue(app, $('AXMainWindow'), ref) !== 0) return 'missed';
    return both(ref[0], ObjC.castObjectToRef, function (w) {
        var p = axPair(w, 'AXPosition'), s = axPair(w, 'AXSize');
        if (!p || !s) throw new Error('AXPosition/AXSize unreadable');
        var d = [p[0] - b.X, p[1] - b.Y, s[0] - b.Width, s[1] - b.Height];
        if (!d.every(function (x) { return Math.abs(x) <= 1; }) || appWindows(pid)[0] !== wid) return 'missed';
        return pressClose(w);
    });
}

// An AXPosition or AXSize as [x, y] or [w, h], read from the value's description
// ("x:176.000000 y:306.000000"): JXA cannot hand AXValueGetValue a pointer to a struct.
function axPair(w, name) {
    var ref = Ref();
    if ($.AXUIElementCopyAttributeValue(w, $(name), ref) !== 0) return null;
    var text = both(ref[0], ObjC.castRefToObject, function (v) {
        if (v.description === undefined) throw new Error('not an object');
        return ObjC.unwrap(v.description);
    });
    var m = /[xw]:\s*(-?[\d.]+)\s+[yh]:\s*(-?[\d.]+)/.exec(String(text));
    return m ? [Number(m[1]), Number(m[2])] : null;
}

// The window's red button, pressed as a click on it would be (the app may still ask to save).
function pressClose(w) {
    var ref = Ref();
    var err = $.AXUIElementCopyAttributeValue(w, $('AXCloseButton'), ref);
    if (err !== 0) return 'error AXCloseButton ' + err;
    var e = both(ref[0], ObjC.castObjectToRef, function (b) { return $.AXUIElementPerformAction(b, $('AXPress')); });
    return e === 0 ? 'ok' : 'error AXPress ' + e;
}
