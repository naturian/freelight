# Freelight

**Spotlight, Lupe, Laserpunkt und Stift für den Logitech Spotlight und Spotlight 2, ohne Logi Options+.**

*[English version](README.md)*

![Freelight in einer Minute: Spotlight, Lupe, Laserpunkt, Stift und die Einstellungen](docs/demo.de.gif)

*Aufgenommen mit Freelight 1.0.0 unter Linux. Fernbedienung und Hand sind simuliert.*

Eine kleine, quelloffene App für Windows, macOS und Linux, die vollständig auf deinem Rechner läuft.
Kein Konto, keine Datensammlung, keine Cloud: Sie geht nie ins Netz. Sie spricht über Logitechs
HID++-Protokoll direkt mit dem Presenter. Jede Fassung ist eigens für ihr System geschrieben und bleibt
deshalb klein: 0,7 MB unter Windows, 2 MB auf dem Mac, ein Paket von 0,6 MB unter Linux.

| System | Stand |
|---|---|
| **Windows 10 und 11** | Fertig. [Herunterladen](#unter-windows-installieren) |
| **macOS ab 12**, Apple und Intel | Fertig. [Herunterladen](#auf-dem-mac) |
| **Linux**, GNOME, KDE Plasma und X11 | Fertig, siehe [was getestet ist](#was-getestet-ist). [Pakete](#unter-linux-installieren) für Ubuntu, Debian und Fedora |

Freelight ist aus [Limelight](https://github.com/raganapa/limelight) von
**[raganapa](https://github.com/raganapa)** entstanden, der die Grundlage dieser App gebaut hat.
Siehe [Danksagung](#danksagung).

![Spotlight](docs/spotlight.png)

| Spotlight, eckig | Lupe |
|---|---|
| ![](docs/squarelight.png) | ![](docs/magnifier.png) |
| **Laserpunkt** | **Stift** |
| ![](docs/laser.png) | ![](docs/draw.png) |

## Funktionen

- **Beide Geräte**, Spotlight (1) und Spotlight 2, auch gleichzeitig. Sind beide verbunden, wählst du unter
  Einstellungen → Tasten in einer Liste, welchen du einstellst.
- **Vier Effekte**, solange du die Highlight-Taste hältst: Spotlight, Lupe, Laserpunkt
  und Stift. Beim Spotlight 2 haben leichter und fester Druck je einen eigenen.
- **Bereich aufziehen**, wenn du magst (Einstellungen → Effekte → Spotlight): Taste halten und ziehen. Der
  Bereich bleibt bis zum nächsten Druck hervorgehoben.
- **Rund oder eckig**: Die Form von Spotlight und Lupe lässt sich wählen (Einstellungen → Effekte), vom Quadrat
  bis zum breiten Streifen für Textzeilen und Tabellen.
- **Jede Taste frei belegbar**: kurz, doppelt und lang gedrückt, zum Beispiel mit erster Folie,
  Schwarzbild, Lautstärke oder einem anderen Halte-Effekt.
- **Sehen, was passiert**: Die Einstellungen spielen jede Aktion auf einem kleinen Bildschirm vor, sobald
  du darauf zeigst, und zeigen beim Drücken einer Taste, was darauf liegt.
- **Lupe mit Livebild**, wenn du magst (Einstellungen → Effekte → Lupe): Videos laufen in ihr weiter.
- **Referentenansicht** (PowerPoint auf Windows und Mac, Keynote, LibreOffice Impress auf Linux): Die Effekte erscheinen auch auf der aktuellen Folie in deiner
  Referentenansicht. So kannst du zeigen, ohne die Präsentation selbst zu sehen. Teile in Videokonferenzen den
  ganzen Bildschirm, nicht nur ein Fenster.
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
  Loslassen stehen bleibt. Bei zwei Bildschirmen bleibt er auf dem mit der Präsentation, solange du die
  Taste hältst. Das lässt sich abschalten.
- **Durchatmen**: eine ruhige Minute vor dem Vortrag, geführt durch Vibration.
- **Vibrationsstärke** (beim Spotlight 2 in drei Stufen) und **nötiger Druck** (Spotlight 2) sind
  einstellbar.
- **Echter Laser** des Spotlight 2: Action-Taste halten. Das macht das Gerät selbst.
- Funktioniert mit den USB-Empfängern, auch mit einem gemeinsam genutzten Logi-Bolt-Empfänger, und
  über Bluetooth.
- Deutsch und Englisch, hell und dunkel, mehrere Monitore mit verschiedener Skalierung.

| Tasten (Windows) | Effekte (Windows) |
|---|---|
| ![](docs/settings.de.png) | ![](docs/effects.de.png) |
| **Vortrag (Windows)** | **Tasten (macOS)** |
| ![](docs/talk.de.png) | ![](docs/settings-mac.de.png) |

## Unter Windows installieren

Mit winget, in einem Terminal:

```
winget install naturian.Freelight
```

Danach Freelight über das Startmenü öffnen.

Oder von Hand:

1. **`Freelight-Setup.exe`** unter [Releases](../../releases) herunterladen, oder `Freelight.exe`,
   wenn du lieber eine einzelne Datei ohne Installation nutzt.
2. Starten. Das Setup installiert nur für dein Benutzerkonto und braucht keine Administratorrechte.
3. Windows SmartScreen meldet eventuell „Der Computer wurde durch Windows geschützt“, weil die App
   nicht signiert ist. Dann **Weitere Informationen → Trotzdem ausführen**.

In beiden Fällen **Logi Options+** und **Logitech Presentation** beenden oder deinstallieren. Sonst steuern mehrere
Programme gleichzeitig den Spotlight.

Freelight sitzt neben der Uhr: Klick öffnet die Einstellungen, Rechtsklick das Menü. Einstellungen
aus Limelight werden beim ersten Start übernommen.

## Auf dem Mac

1. **`Freelight-mac.zip`** unter [Releases](../../releases) herunterladen
   und entpacken. Oder die App [selbst bauen](README.md#building-from-source) (englisch).
2. `Freelight.app` in deinen Ordner „Programme“ legen und öffnen. macOS lehnt das ab, denn Apple kennt die App
   nicht: Sie ist nicht notarisiert.
3. **Systemeinstellungen → Datenschutz & Sicherheit** öffnen, nach unten scrollen und **Dennoch öffnen**
   anklicken. Das ist nur einmal nötig.

Freelight sitzt in der Menüleiste. macOS fragt nach bis zu drei Freigaben. Welche
fehlt, steht unter **Einstellungen → Allgemein**:

| Freigabe | Wofür |
|---|---|
| Eingabeüberwachung | Sieht die Bewegung des Spotlights. Daran erkennt Freelight das leichte Halten |
| Bedienungshilfen (ab macOS 27 „Gerätesteuerung und Datenzugriff“) | Drückt die Tasten und klickt, wie du es eingestellt hast |
| Bildschirmaufnahme | Nur für die Lupe und die Effekte in der Referentenansicht. Gespeichert wird nichts |

- **Logi Options+** beenden, sonst steuert es den Spotlight ebenfalls.
- Das Trackpad reagiert nicht, solange der Empfänger steckt? macOS hält ihn für eine Maus. Schalte unter
  *Systemeinstellungen → Bedienungshilfen → Zeigersteuerung* die Option aus, die das integrierte Trackpad bei
  angeschlossener Maus ignoriert, oder sieh dir [mac/trackpad](mac/trackpad) an.

## Unter Linux installieren

Lade das Paket unter [Releases](../../releases) herunter, oder bau es mit
`linux/package.sh`. Dann in dem Ordner, in dem es liegt:

| System | Befehl |
|---|---|
| Ubuntu ab 24.04, Debian 13 | `sudo apt install ./freelight_*_amd64.deb` |
| Fedora ab 44 | `sudo dnf install ./freelight-*.x86_64.rpm` |

Das Paket bringt eine Regel mit: Wer am Rechner sitzt, darf die Presenter benutzen, und seine Programme dürfen
Tasten und Klicks senden. Was das bedeutet, steht in [linux/README.md](linux/README.md#access-to-the-remotes)
(englisch).

| Desktop | Was geht |
|---|---|
| **GNOME** 45 bis 51, Wayland | Alles. **Melde dich einmal ab und wieder an**, öffne Freelight und klicke bei der Erweiterung auf „Einschalten“: Nur so lässt GNOME etwas über eine Präsentation zeichnen |
| **KDE Plasma** 5.27 und 6, Wayland | Alles, sofort. Die Lupe zeigt ein Standbild, das zweimal in der Sekunde erneuert wird, mit *Livebild* bis zu zehnmal, ein Video ruckelt darin also |
| **X11**: Xfce, Cinnamon, MATE und andere | Alles. Esc beendet Effekt und Präsentation zugleich |
| **Sway** und ähnliche | Die Tasten und die meisten Effekte. Keine Lupe, kein Esc, und den Timer startest du von Hand |

Beende **Solaar**, **Projecteur** oder **logiops**, falls eines davon läuft. Sonst steuern mehrere Programme den
Spotlight. `sudo apt remove freelight` oder `sudo dnf remove freelight` entfernt alles wieder, bis auf deine
Einstellungen.

## Datenschutz

Freelight enthält keinerlei Netzwerkfunktionen. Das System meldet ihm Tastendrücke und Klicks aller Geräte,
denn eine Zeichnung muss verschwinden, wenn du die Folie mit der Tastatur wechselst, und Esc beendet einen
Effekt. Was auf anderen Geräten getippt wird, blockiert, speichert und protokolliert Freelight nicht. Das
Bild für die Lupe bleibt im Arbeitsspeicher. Alles Weitere steht in der [Datenschutzerklärung](PRIVACY.md#datenschutzerklärung-von-freelight).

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

Deine Einstellungen nimmst du unter **Allgemein → Einstellungen als Datei** auf einen anderen Rechner mit, auch zwischen
Windows, Mac und Linux: dort sichern, hier laden. Ob Freelight beim Anmelden startet, pausiert ist oder ein Alarm gestellt
ist, bleibt auf jedem Rechner, wie es ist.

## Wenn etwas nicht klappt

- **Eine Taste reagiert nicht:** *Einstellungen → Tasten* zeigt jede Taste, die ankommt, und was sie tut. Fehlt
  eine, hört Freelight sie nicht: das Gerät wecken oder den Empfänger abziehen und neu einstecken.
- **„Suche deinen Spotlight …“:** Eine Taste drücken, um das Gerät zu wecken. Der Empfänger muss
  stecken oder das Gerät in den Bluetooth-Einstellungen gekoppelt sein.
- **Effekte flackern oder erscheinen doppelt:** Logi Options+, Logitech Presentation oder Limelight
  läuft noch.
- **Der Mauszeiger ist weg:** Freelight neu starten, dann ist er wieder da.
- **Einstellungen:** unter Windows `%APPDATA%\Freelight\settings.ini` (aus dem Microsoft Store: in
  `%LOCALAPPDATA%\Packages`, im Ordner von Freelight, unter `LocalCache`), auf dem Mac
  `~/Library/Application Support/Freelight/settings.ini`, unter Linux `~/.config/freelight/settings.ini`.
  Ein Protokoll führt Freelight nicht.

## Was getestet ist

| | Mit echten Geräten erprobt | Bisher nur automatisch getestet |
|---|---|---|
| **Windows 11** | Spotlight 1 und 2 am USB-Empfänger, mit PowerPoint: Effekte, Formen, Bereich aufziehen, Tasten, Halten und Bewegen, eigene Tasten, Zeigertempo, Vibration, Durchatmen, Uhr auf dem eigenen Bildschirm. Beide auch über Bluetooth | Akku-Alarm, die blinkende Uhr am Vortragsende |
| **macOS 27** | Spotlight 2 am USB-Empfänger, mit PowerPoint: alle Tasten, Spotlight, Lupe, ausgeblendeter Mauszeiger, Zeigertempo. Spotlight 1, und beide über Bluetooth | Formen, Bereich aufziehen, das neue Durchatmen, Stift, Uhr mit zwei Bildschirmen, Start beim Anmelden, ältere macOS-Versionen |
| **Linux** | Spotlight 1 und 2 am USB-Empfänger und über Bluetooth, in virtuellen Maschinen mit Ubuntu 26.04 (GNOME 50) und Fedora 45 (Plasma 6.8): Blättern, Spotlight, Laserpunkt, Lupe, Stift, Zeigertempo, Einstellungen | Formen, Bereich aufziehen, das neue Durchatmen, wie flüssig es auf einem echten Rechner läuft, X11, Uhr mit zwei Bildschirmen, andere Versionen von GNOME (46, 48 und 51 ohne Bildschirm) und Plasma (5.27 ohne Bildschirm) |

Technische Einzelheiten und die Bauanleitung stehen in der [englischen Fassung](README.md).

## Autor

Freelight stammt von **[naturian](https://github.com/naturian)**. Fragen, Ideen und Fehlermeldungen gern unter
[Issues](../../issues).

## Danksagung

- **[raganapa](https://github.com/raganapa) und [Limelight](https://github.com/raganapa/limelight)**:
  die ursprüngliche App. Effekte, HID++-Grundlage und Setup stammen von dort, und der
  vollständige Verlauf des Originals ist Teil dieses Repositorys.
- [spotlight2-linux (foco)](https://github.com/fmesasc/spotlight2-linux) und
  [Projecteur](https://github.com/gbin/Projecteur): Erkenntnisse zu Tasten und Druckstufen.
- [Solaar](https://github.com/pwr-Solaar/Solaar): Dokumentation von HID++.

Freelight gehört nicht zu Logitech und wird nicht von Logitech unterstützt. „Logitech“, „Spotlight“
und „Logi Options+“ sind Marken von Logitech.

## Lizenz

MIT, siehe [LICENSE](LICENSE).
