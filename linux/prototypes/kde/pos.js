// SPDX-License-Identifier: MIT
// KWin script (Plasma 5 and 6): tells Freelight where the pointer is, and which window is active and fills a screen.
function tell(what) {
    var a = Array.prototype.slice.call(arguments, 1);
    callDBus.apply(null, ["org.freelight.Versuch", "/", "org.freelight.Versuch", what].concat(a));
}
function describe(w) {
    return w ? [String(w.resourceClass), String(w.caption), w.fullScreen, w.active, w.pid, w.frameGeometry ? w.frameGeometry.x + "," + w.frameGeometry.y + " " + w.frameGeometry.width + "x" + w.frameGeometry.height : "", String(w.internalId), w.fullScreen ? "shows on " + w.screen + (w.output ? w.output.name : "") : ""].join("; ") : "nothing";
}
var windows = workspace.windowList ? workspace.windowList() : workspace.clientList();
var activated = workspace.windowActivated || workspace.clientActivated;
var added = workspace.windowAdded || workspace.clientAdded;
function watch(w) { w.fullScreenChanged.connect(function () { tell("Full", describe(w)); }); }
for (var i = 0; i < windows.length; ++i) { watch(windows[i]); tell("Window", describe(windows[i])); }
added.connect(watch);
activated.connect(function (w) { tell("Active", describe(w)); });
tell("Active", describe(workspace.activeWindow || workspace.activeClient));
workspace.cursorPosChanged.connect(function () { tell("Pos", workspace.cursorPos.x, workspace.cursorPos.y); });
tell("Pos", workspace.cursorPos.x, workspace.cursorPos.y);
