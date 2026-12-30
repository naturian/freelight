# Freelight

**Spotlight, Lupe, Laserpunkt und Stift für den Logitech Spotlight und Spotlight 2, ohne Logi Options+.**

*[English version](README.md)*

Eine kleine, quelloffene Windows-App, die vollständig auf deinem Rechner läuft. Kein Konto, keine
Datensammlung, keine Cloud. Sie spricht über Logitechs HID++-Protokoll direkt mit dem Presenter.

Freelight ist aus [Limelight](https://github.com/raganapa/limelight) von
**[raganapa](https://github.com/raganapa)** entstanden, der die Grundlage dieser App gebaut hat.
Siehe [Danksagung](#danksagung).

![Spotlight](docs/spotlight.png)

## Funktionen

- **Beide Geräte**, Spotlight (1) und Spotlight 2, auch gleichzeitig.
- **Fünf Effekte**, solange du die Highlight-Taste hältst: Spotlight, Rechteck, Lupe, Laserpunkt
  und Stift. Beim Spotlight 2 haben leichter und fester Druck je einen eigenen.
- **Jede Taste frei belegbar**: kurz, doppelt und lang gedrückt, zum Beispiel mit erster Folie,
  Schwarzbild, Lautstärke oder einem anderen Halte-Effekt.
- **Sehen, was passiert**: Die Einstellungen spielen jede Aktion auf einem kleinen Bildschirm vor, sobald
  du darauf zeigst, und zeigen beim Drücken einer Taste, was darauf liegt.
- **Stabilisator**: nimmt das Zittern der Hand aus den Effekten, vor allem aus der Lupe.
- **Halten und bewegen**: „Weiter“ oder „Zurück“ halten und den Spotlight bewegen, um zu scrollen, die
  Lautstärke zu ändern oder zu schwenken (in PowerPoint bei vergrößerter Folie). Oder beim Halten schnell
  weiterblättern.
- **Eigene Tasten**: eine Taste deiner Wahl, auch mit Strg, Alt oder Umschalt (nicht Esc oder die
  Windows-Taste).
- **Vortragstimer**: startet mit deinem ersten „Weiter“ und vibriert vor dem Ende und am Ende. Bei zwei
  Bildschirmen zeigt er die Restzeit auf deinem: dort, wo PowerPoint die Referentenansicht hat, sonst auf
  dem Hauptbildschirm, solange die Präsentation auf dem anderen läuft. Wenn es darauf ankommt, wird sie groß
  und blinkt, denn der Spotlight 2 vibriert nur sanft.
- **Alarme**: zu einer Uhrzeit und bei schwachem Akku.
- **Zeiger**: Geschwindigkeit, bei jeder Folie zurück in die Mitte, oder ein Effekt, der nach dem
  Loslassen stehen bleibt.
- **Durchatmen**: 75 ruhige Sekunden vor dem Vortrag, geführt durch Vibration.
- **Vibrationsstärke** (Spotlight 1) und **nötiger Druck** (Spotlight 2) sind einstellbar.
- **Echter Laser** des Spotlight 2: Action-Taste halten. Das macht das Gerät selbst.
- Funktioniert mit den USB-Empfängern, auch mit einem gemeinsam genutzten Logi-Bolt-Empfänger, und
  über Bluetooth.
- Deutsch und Englisch, hell und dunkel, mehrere Monitore mit verschiedener Skalierung.

| Tasten | Vortrag |
|---|---|
| ![](docs/settings.de.png) | ![](docs/talk.de.png) |

## Installieren

1. **`Freelight-Setup.exe`** unter [Releases](../../releases) herunterladen, oder `Freelight.exe`,
   wenn du lieber eine einzelne Datei ohne Installation nutzt.
2. Starten. Das Setup installiert nur für dein Benutzerkonto und braucht keine Administratorrechte.
3. Windows SmartScreen meldet eventuell „Der Computer wurde durch Windows geschützt“, weil die App
   nicht signiert ist. Dann **Weitere Informationen → Trotzdem ausführen**.
4. **Logi Options+** und **Logitech Presentation** beenden oder deinstallieren. Sonst steuern mehrere
   Programme gleichzeitig den Spotlight.

Freelight sitzt neben der Uhr: Klick öffnet die Einstellungen, Rechtsklick das Menü. Einstellungen
aus Limelight werden beim ersten Start übernommen.

## Was die Tasten tun

| Druck | Spotlight 2 | Spotlight (1) |
|---|---|---|
| Highlight halten | Spotlight (leicht), Laserpunkt (fest) | Spotlight |
| Highlight kurz | Mausklick | Mausklick |
| Highlight doppelt | – | Wechselt zwischen Spotlight und Lupe beim Halten |
| Weiter, Zurück | Nächste und vorherige Folie | Nächste und vorherige Folie |
| Zurück halten | Erste Folie | Erste Folie |
| Action kurz | Präsentation starten oder beenden | – |
| Action doppelt | Durchatmen | – |
| Action halten | Echter Laser. **Nie auf Augen richten.** | – |

Das ist die Werkseinstellung. Alles außer dem echten Laser änderst du unter
**Einstellungen → Tasten**. Unter **Allgemein → Werkseinstellungen** kommst du wieder zurück.

## Wenn etwas nicht klappt

- **Eine Taste reagiert nicht:** *Einstellungen → Tasten* zeigt jede Taste, die ankommt, und was sie tut. Fehlt
  eine, prüft *Hilfe → Diagnose öffnen* jede Taste einzeln.
- **„Suche deinen Spotlight …“:** Eine Taste drücken, um das Gerät zu wecken. Der Empfänger muss
  stecken oder das Gerät in den Bluetooth-Einstellungen gekoppelt sein.
- **Effekte flackern oder erscheinen doppelt:** Logi Options+, Logitech Presentation oder Limelight
  läuft noch.
- **Der Mauszeiger ist weg:** Freelight neu starten, dann ist er wieder da.
- **Protokoll:** `%LOCALAPPDATA%\Freelight\freelight.log`. Einstellungen:
  `%APPDATA%\Freelight\settings.ini`.

## Was getestet ist

Der Spotlight 2 (Logi-Bolt-Empfänger) und der Spotlight 1 (eigener Empfänger) sind an echten Geräten
mit PowerPoint unter Windows 11 getestet, beide auch über Bluetooth. Akku-Alarm und blinkende Uhr am
Vortragsende sind bisher nur durch automatische Tests geprüft.

Freelight gibt es auch für macOS und Linux, dort wird es noch erprobt: siehe den Zweig
[linux](../../tree/linux) und die eigenen [Releases](../../releases).

Technische Einzelheiten und die Bauanleitung stehen in der [englischen Fassung](README.md).

## Autor

Freelight stammt von **[naturian](https://github.com/naturian)**. Fragen, Ideen und Fehlermeldungen gern unter
[Issues](../../issues).

## Danksagung

- **[raganapa](https://github.com/raganapa) und [Limelight](https://github.com/raganapa/limelight)**:
  die ursprüngliche App. Effekte, HID++-Grundlage, Diagnose und Setup stammen von dort, und der
  vollständige Verlauf des Originals ist Teil dieses Repositorys.
- [spotlight2-linux (foco)](https://github.com/fmesasc/spotlight2-linux) und
  [Projecteur](https://github.com/gbin/Projecteur): Erkenntnisse zu Tasten und Druckstufen.
- [Solaar](https://github.com/pwr-Solaar/Solaar): Dokumentation von HID++.

Freelight gehört nicht zu Logitech und wird nicht von Logitech unterstützt. „Logitech“, „Spotlight“
und „Logi Options+“ sind Marken von Logitech.

## Lizenz

MIT, siehe [LICENSE](LICENSE).
