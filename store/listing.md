# The page in the Microsoft Store

What goes into Partner Center for Freelight. The name of the product is only **Freelight**: the
[rules of the Store](https://learn.microsoft.com/windows/apps/publish/store-policies) allow no description in it (10.1.1), and no
names of other products in the search terms (10.1.3).

| Field | Value |
|---|---|
| Price | Free |
| Category | Productivity |
| Privacy policy | https://github.com/naturian/freelight/blob/main/PRIVACY.md |
| Website | https://github.com/naturian/freelight |
| Support contact | https://github.com/naturian/freelight/issues |
| Does it access, collect or transmit personal information? | No data leaves the computer; see the privacy policy |
| Age rating | Utility; every question about content: no |
| Hardware (System requirements) | Mouse; Logitech Spotlight presentation remote is named in the description |
| Pictures | From the workflow "store", artifact `store-pictures` |

## English

**Short description**

Spotlight, magnifier, laser dot and drawing for the Logitech Spotlight and Spotlight 2 presentation remotes. Small, local, free and open source.

**Description**

Freelight needs a Logitech Spotlight or Spotlight 2 presentation remote, with its USB receiver or over Bluetooth. It is an independent app, not made, endorsed or supported by Logitech. Quit Logi Options+ or Logitech Presentation while you use it: both would try to control the remote.

Hold the highlight button and show your audience where to look: with a spotlight, a magnifier, a laser dot or a pen. Freelight is small, runs quietly next to the clock and never goes online. No account, no telemetry, no advertising.

• Four effects. On the Spotlight 2, a light and a hard press each have their own.
• Round or angular: choose the shape of the spotlight and the magnifier, or draw the lit area yourself.
• Every button is yours: give each short, double and long press an action, such as first slide, black screen, volume or a key of your choice.
• See what it does: Settings plays every action on a small screen before you choose it.
• Magnifier with a live picture, if you want it: videos go on in the lens.
• Stabilizer against a trembling hand.
• Talk timer: the remote vibrates before the end and at the end. With a second screen you see the time left.
• Settings as a file, to take them to another computer.
• Alarms at a time of day and when the battery of the remote runs low.
• Pointer speed, vibration and the force of the hard press can be set.
• A calm breathing exercise before the talk, guided by vibration.
• Works with several monitors, light and dark, in English and German.

Freelight is open source (MIT License) and grew out of Limelight by raganapa. The source code is on GitHub: github.com/naturian/freelight

Logitech, Spotlight and Logi Options+ are trademarks of Logitech.

**Search terms** (7 at most)

presenter, presentation remote, laser pointer, screen magnifier, slide clicker, talk timer, pointer highlight

## Deutsch

**Kurzbeschreibung**

Spotlight, Lupe, Laserpunkt und Stift für die Presenter Logitech Spotlight und Spotlight 2. Klein, lokal, kostenlos und quelloffen.

**Beschreibung**

Freelight braucht einen Presenter Logitech Spotlight oder Spotlight 2, mit USB-Empfänger oder über Bluetooth. Es ist eine unabhängige App und wird von Logitech weder hergestellt noch empfohlen oder unterstützt. Beende Logi Options+ oder Logitech Presentation, solange du Freelight benutzt: Beide würden den Presenter steuern wollen.

Halte die Highlight-Taste und zeig deinem Publikum, wo es hinschauen soll: mit Spotlight, Lupe, Laserpunkt oder Stift. Freelight ist klein, läuft unauffällig neben der Uhr und geht nie ins Internet. Kein Konto, keine Telemetrie, keine Werbung.

• Vier Effekte. Beim Spotlight 2 haben leichtes und festes Drücken je einen eigenen.
• Rund oder eckig: Wähle die Form von Spotlight und Lupe, oder zieh den Bereich selbst auf.
• Jede Taste gehört dir: Kurz, doppelt und lang drücken bekommen je eine Aktion, zum Beispiel erste Folie, schwarzer Bildschirm, Lautstärke oder eine eigene Taste.
• Sehen, was passiert: Die Einstellungen spielen jede Aktion auf einem kleinen Bildschirm vor, bevor du sie auswählst.
• Lupe auf Wunsch mit Livebild: Videos laufen in der Lupe weiter.
• Stabilisator gegen eine zittrige Hand.
• Vortrags-Timer: Der Presenter vibriert vor dem Ende und am Ende. Mit zweitem Bildschirm siehst du die Restzeit.
• Einstellungen als Datei sichern und auf einem anderen Rechner laden.
• Alarm zu einer Uhrzeit und bei schwachem Akku des Presenters.
• Zeigertempo, Vibration und der nötige Druck für festes Drücken sind einstellbar.
• Eine ruhige Atemübung vor dem Vortrag, geführt durch Vibration.
• Mehrere Bildschirme, hell und dunkel, Deutsch und Englisch.

Freelight ist quelloffen (MIT-Lizenz) und aus Limelight von raganapa entstanden. Der Quellcode liegt auf GitHub: github.com/naturian/freelight

Logitech, Spotlight und Logi Options+ sind Marken von Logitech.

**Suchbegriffe** (höchstens 7)

Presenter, Präsentation, Laserpointer, Bildschirmlupe, Folien, Vortrag Timer, Zeiger hervorheben

## Notes for certification

> Freelight is a companion app for the Logitech Spotlight and Spotlight 2 presentation remotes. It can be tested without a remote:
>
> 1. Start Freelight. The settings window opens. The icon next to the clock opens it again.
> 2. Open the tab "Effects", choose an effect and click "Show on screen". It follows the mouse. Click again or press Esc to end it.
> 3. The tab "Buttons" plays every action on a small screen when you point at it.
>
> Without a remote the window says that it is looking for one. That is expected.
>
> The app has no network code. It needs no account. It does not install drivers or services.

**Why runFullTrust?**

> Freelight is a classic Win32 desktop app packaged as MSIX. It talks to the remote through the Windows HID API, draws its effects in transparent windows above other programs, hears of key presses and mouse motion while another program is in front (Raw Input), and sends slide keys and clicks (SendInput). Sandboxed apps cannot do this. It runs with the rights of the user, never as an administrator.
