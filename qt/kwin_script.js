// SPDX-License-Identifier: MIT
// Freelight's script inside KWin, for Plasma 5.27 and 6: tells the app which windows fill a screen and which one has the keyboard, and
// where the pointer is while the app wants to know that. It decides nothing, and changes nothing but who has the keyboard, in two cases in
// older versions, see below. Loaded and taken away again by kwin.cpp, which writes address and number of the app in place of the words
// below. Tells nobody else, and of the titles only the one of the window with the keyboard (Google Slides in a browser is known by nothing else).
var APP = "@APP@", PID = Number("@PID@"), PATH = "/KWin", FACE = "org.freelight.KWin";

function rect(r) { return [r.x, r.y, r.width, r.height]; }

// ---- windows
function here(w) {  // it can be seen: not minimized, on this desktop and in this activity
    if (w.deleted || w.minimized || w.hidden || !(w.normalWindow || w.dialog)) return false;
    if (w.activities && w.activities.length && workspace.currentActivity && w.activities.indexOf(workspace.currentActivity) < 0) return false;
    if (w.onAllDesktops) return true;
    if (workspace.clientList) return w.desktop === workspace.currentDesktop;  // Plasma 5: numbers
    if (!w.desktops || !w.desktops.length) return true;
    var now = workspace.currentDesktopForScreen && w.output ? workspace.currentDesktopForScreen(w.output)  // Plasma 6.7
                                                            : workspace.currentDesktop;
    for (var i = 0; i < w.desktops.length; ++i)
        if (w.desktops[i] && now && w.desktops[i].id === now.id) return true;
    return false;
}

function all() {  // from back to front
    if (workspace.stackingOrder) return Array.prototype.slice.call(workspace.stackingOrder);
    return Array.prototype.slice.call(workspace.clientList()).sort(function (a, b) { return a.stackingOrder - b.stackingOrder; });
}

function areas() {  // of each screen, what panels leave free
    var out = {};
    try {
        for (var i = 0; workspace.screens && i < workspace.screens.length; ++i)
            out[workspace.screens[i].name] = rect(workspace.clientArea(KWin.MaximizeArea, workspace.screens[i], workspace.currentDesktop));
        for (var n = 0; !workspace.screens && n < workspace.numScreens; ++n) {
            var a = rect(workspace.clientArea(KWin.MaximizeArea, n, workspace.currentDesktop));
            var s = workspace.clientArea(KWin.ScreenArea, n, workspace.currentDesktop);
            out[s.x + "," + s.y] = a;
        }
    } catch (e) {}  // then the clock may lie below a panel
    return out;
}

var told = "", silent = null;
function tell() {
    if (silent) return;
    var active = workspace.activeWindow || workspace.activeClient, out = [], list = all();
    for (var i = list.length - 1; i >= 0; --i) {
        var w = list[i];
        if (!w || !here(w) || !(w.fullScreen || w === active)) continue;
        out.push({ app: String(w.resourceClass || w.desktopFileName), title: w === active ? String(w.caption) : "", at: rect(w.frameGeometry),
                   pid: w.pid, focused: w === active, full: w.fullScreen, id: String(w.internalId) });
    }
    var text = JSON.stringify({ windows: out, areas: areas() });
    if (text === told) return;
    told = text;
    callDBus(APP, PATH, FACE, "Windows", text);
}

var later = new QTimer();  // much changes at once
later.singleShot = true;
later.interval = 20;
later.timeout.connect(tell);
function changed() { if (!later.active) later.start(); }

function listen(to, names) {  // some signals have another name in Plasma 5
    for (var i = 0; i < names.length; ++i)
        if (to[names[i]] && to[names[i]].connect) to[names[i]].connect(changed);
}
function watch(w) {
    listen(w, ["fullScreenChanged", "minimizedChanged", "hiddenChanged", "frameGeometryChanged", "captionChanged", "desktopChanged",
               "desktopsChanged", "activitiesChanged", "stackingOrderChanged", "outputChanged", "windowClassChanged"]);
}
all().forEach(watch);
(workspace.windowAdded || workspace.clientAdded).connect(function (w) { watch(w); changed(); });
listen(workspace, ["windowRemoved", "clientRemoved", "windowActivated", "clientActivated", "currentDesktopChanged", "currentVirtualDesktopChanged",
                   "currentActivityChanged", "screensChanged", "numberScreensChanged", "virtualScreenGeometryChanged"]);
tell();

// ---- the keyboard
// Up to Plasma 6.2 (without screenOrder) KWin passes on one release of Esc to the show although we have taken the press: the first one since
// it runs. LibreOffice then ends the show. So that one time nobody has the keyboard until the key is up again, or for a moment.
function hand(w) {
    if (workspace.clientList) workspace.activeClient = w;
    else workspace.activeWindow = w;
}
function up() {
    var w = silent;
    late.stop();
    silent = null;
    if (w && !(workspace.activeWindow || workspace.activeClient)) hand(w);
    changed();
}
var late = new QTimer(), first = !workspace.screenOrder;
late.singleShot = true;
late.interval = 1500;
late.timeout.connect(up);
function down() {
    if (!first) return;
    first = false;
    silent = workspace.activeWindow || workspace.activeClient;
    if (!silent) return;
    hand(null);
    late.start();
}
(workspace.windowRemoved || workspace.clientRemoved).connect(function (w) { if (w === silent) silent = null; });

// Plasma 5 gives the keyboard to a window of ours that is clicked on, although it wants none (Plasma 6 asks first). The keys of the
// remote would then go nowhere, for example after the clock was dragged. So whoever had it gets it back at once.
if (workspace.clientActivated) {
    var before = workspace.activeClient;
    workspace.clientActivated.connect(function (w) {
        if (w && w.onScreenDisplay && w.pid === PID) {
            if (before) workspace.activeClient = before;
        } else if (w) {
            before = w;
        }
    });
    workspace.clientRemoved.connect(function (w) { if (w === before) before = null; });
}

// ---- the pointer, only while the app wants it, and not more often than a screen can show
var following = false, last = 0;
function where() {
    last = Date.now();
    callDBus(APP, PATH, FACE, "Pointer", workspace.cursorPos.x, workspace.cursorPos.y);
}
var soon = new QTimer();
soon.singleShot = true;
soon.timeout.connect(where);
function moved() {
    var rest = 7 - (Date.now() - last);
    if (rest <= 0 || rest > 7) where();
    else if (!soon.active) soon.start(rest);
}
function follow(on) {
    if (on !== following) {
        if (on) workspace.cursorPosChanged.connect(moved);
        else workspace.cursorPosChanged.disconnect(moved);
        following = on;
    }
    if (on) where();
}

// ---- Esc
// It is taken over by the app, in kglobalaccel, which would keep it for a program that is gone. If the app crashes, its guard gives it back. If
// both are killed at once only we are left to do it.
var alive = new QTimer();
alive.interval = 3000;
alive.timeout.connect(function () {
    callDBus("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner", APP, function (there) {
        if (there || !alive.active) return;
        alive.stop();
        callDBus("org.kde.kglobalaccel", "/kglobalaccel", "org.kde.KGlobalAccel", "unregister", "freelight", "end-effect");
    });
});

// ---- what the app wants: it answers this call when there is something, or after a while with nothing
function ask() {
    callDBus(APP, PATH, FACE, "Next", function (what) {
        String(what || "").split(" ").forEach(function (w) {
            if (w === "follow" || w === "rest") follow(w === "follow");
            if (w === "esc") alive.start();
            if (w === "noesc") alive.stop();
            if (w === "down") down();
            if (w === "up") up();
        });
        ask();
    });
}
ask();
