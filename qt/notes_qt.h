// SPDX-License-Identifier: MIT
// Linux: what does not work on which desktop, and what to do about it, in the words of the user. All of it in one place, so that
// it stays one voice. The settings window shows these where they apply (Desktop::Notes), never the screen in a talk.
#pragma once
#include "desktop.h"

namespace notes {
inline Note NoDrawing() {
  return {Note::General, Tr(L"Freelight cannot show effects on this desktop. The buttons work. Start the timer by hand.",
                            L"Auf diesem Desktop kann Freelight keine Effekte zeigen. Die Tasten gehen. Starte den Timer von Hand.")};
}
// Effects, but the windows of others cannot be seen (Sway, Hyprland, COSMIC).
inline Note NoWindows() {
  return {Note::General, Tr(L"Freelight cannot tell here whether a presentation is running. Start the timer by hand.",
                            L"Freelight erkennt hier nicht, ob eine Präsentation läuft. Starte den Timer von Hand.")};
}
// On the page of the timer, in place of "As soon as a presentation is running".
inline Note TimerByHand() {
  return {Note::Timer, Tr(L"Only by hand: Freelight cannot tell here whether a presentation is running",
                          L"Nur von Hand: Freelight erkennt hier nicht, ob eine Präsentation läuft")};
}
inline Note PagingUnseen() {
  return {Note::Drawing, Tr(L"Paging on the keyboard or with another mouse does not clear the drawing here.",
                            L"Beim Blättern auf der Tastatur oder mit einer anderen Maus bleibt die Zeichnung hier stehen.")};
}

// ---- GNOME
inline Note ExtensionMissing() {
  return {Note::General,
          Tr(L"GNOME only lets its own extensions draw over a presentation. Install the Freelight extension, then log out and in again "
             L"once. Until then the buttons work, but start the timer by hand.",
             L"GNOME lässt nur eigene Erweiterungen über eine Präsentation zeichnen. Installiere die Freelight-Erweiterung und melde "
             L"dich danach einmal ab und wieder an. Bis dahin gehen die Tasten, aber starte den Timer von Hand."), true};
}
inline Note ExtensionOff() {  // GNOME knows it: a button switches it on
  return {Note::General,
          Tr(L"The Freelight extension is switched off. Without it GNOME shows no effects.",
             L"Die Freelight-Erweiterung ist ausgeschaltet. Ohne sie zeigt GNOME keine Effekte."),
          true, L"", Tr(L"Switch on", L"Einschalten")};
}
inline Note ExtensionUnknown() {
  return {Note::General, Tr(L"Log out and in again once, then Freelight can show its effects.",
                            L"Melde dich einmal ab und wieder an, dann kann Freelight seine Effekte zeigen."), true};
}
inline Note ExtensionOld() {
  return {Note::General, Tr(L"Freelight was updated. Please log out and in again once.",
                            L"Freelight wurde aktualisiert. Bitte melde dich einmal ab und wieder an."), true};
}
inline Note ExtensionSilent() {
  return {Note::General,
          Tr(L"The Freelight extension does not answer, perhaps because another program is using it. Freelight goes on trying.",
             L"Die Freelight-Erweiterung antwortet nicht, vielleicht weil ein anderes Programm sie benutzt. Freelight versucht es weiter.")};
}
inline Note ExtensionUnfit() {
  return {Note::General,
          Tr(L"The extension does not know this version of GNOME yet. The buttons work, the effects do not. Start the timer by hand.",
             L"Die Erweiterung kennt diese GNOME-Version noch nicht. Die Tasten gehen, die Effekte nicht. Starte den Timer von Hand.")};
}

// ---- KDE and others with a layer shell
// Only where there is a touch screen, and we may not pass a tap on.
inline Note NoTouch() {
  return {Note::General, Tr(L"While an effect is on, tapping on the touch screen does nothing here.",
                            L"Während ein Effekt an ist, bewirkt Tippen auf dem Touchscreen hier nichts.")};
}
inline Note LensNeedsPackage() {
  return {Note::Lens, Tr(L"The magnifier needs Freelight to be installed as a package.",
                         L"Für die Lupe muss Freelight als Paket installiert sein.")};
}
}  // namespace notes
