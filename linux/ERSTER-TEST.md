# Freelight auf einem echten Linux-Rechner ausprobieren

In virtuellen Maschinen läuft Freelight mit beiden Presentern. Offen ist, ob es auf einem echten Rechner auch **flüssig** ist. Das probierst du
hier von einem USB-Stick aus. Auf der Festplatte wird nichts installiert. Rechne mit etwa einer Stunde für beide Systeme. Wenn du nur eines
schaffst, nimm Ubuntu.

**Du brauchst**

- einen USB-Stick mit mindestens 8 GB. **Alles darauf wird gelöscht.**
- einen zweiten, gewöhnlichen Stick mit den Dateien `freelight_…_amd64.deb` und `freelight-….x86_64.rpm` und einer Präsentation
- beide Spotlights mit Empfängern, und Internet am Rechner

Am meisten sagt ein Rechner mit Grafik von Intel oder AMD. Für NVIDIA hat das Live-System nur den freien Treiber: Ruckelt es dort, liegt es
vielleicht daran.

## 1. Den Stick schreiben (unter Windows)

1. Lade den **Fedora Media Writer** für Windows von <https://fedoraproject.org/kde/download> und starte ihn. Er schreibt beide Systeme.
2. **Für Ubuntu:** Lade die Desktop-Fassung 26.04 von <https://ubuntu.com/download/desktop> (6,5 GB). Wähle im Media Writer „.iso-Datei auswählen“
   und dann diese Datei. **Für Fedora:** Wähle „Automatisch herunterladen“ und dort „Fedora KDE Plasma Desktop“.
3. Zieh alle anderen Sticks ab. Prüfe beim USB-Laufwerk Name und Größe, dann „Schreiben“. **Ab hier ist der Stick leer.**

Will Windows den Stick danach formatieren: Nein. „Wiederherstellen“ im Media Writer macht später wieder einen normalen Stick daraus.

## 2. Davon starten

1. Ist deine Festplatte verschlüsselt, halte den BitLocker-Schlüssel bereit (<https://aka.ms/myrecoverykey>). Meist fragt niemand danach.
2. Stick einstecken. In Windows **Umschalt gedrückt halten** und „Neu starten“ klicken, dann „Ein Gerät verwenden“ und den Stick wählen. Fehlt
   das, drück beim Einschalten F12, F11, F9 oder F8, je nach Hersteller. Secure Boot darf anbleiben.
3. Nimm im ersten Menü den obersten Eintrag („Try or Install Ubuntu“ oder „Start Fedora…“).

**Auf dem Schreibtisch liegt „Install …“. Das bitte nicht anklicken.**

## 3a. Ubuntu

1. Im Willkommensfenster: Deutsch, immer „Weiter“, WLAN verbinden, die Aktualisierung überspringen. Dann **„Ubuntu ausprobieren“**, nicht
   „installieren“.
2. Zweiten Stick einstecken und links in der Leiste öffnen. Rechtsklick auf eine freie Stelle, „Open in Terminal“. Tippe `sudo apt install ./free`,
   dann Tabulatortaste, Enter, und bei der Frage noch einmal Enter. Der Hinweis „unsandboxed“ am Ende ist harmlos.
3. **Ab- und wieder anmelden**, vorher kennt GNOME die Erweiterung nicht: oben rechts auf das Ausschaltsymbol, noch einmal darauf, „Log Out“. Dann
   auf „Live session user“ klicken, ein Passwort gibt es nicht. Das Willkommensfenster diesmal mit dem Kreuz schließen.
4. Windows-Taste, `freelight` tippen, Enter. Bei „Die Freelight-Erweiterung ist ausgeschaltet“ auf **Einschalten**. Der Hinweis verschwindet.

## 3b. Fedora mit KDE

1. Willkommensfenster mit „Skip“ schließen, WLAN unten rechts verbinden. Auch die **Tastatur ist englisch**: Y und Z sind vertauscht.
2. Zweiten Stick einstecken und unten rechts beim Stick-Symbol „Mount and Open“ wählen. Im Fenster Umschalt+F4 drücken,
   `sudo dnf install free` tippen, Tabulatortaste, Enter. Die Frage mit y bestätigen, also mit der Taste Z.
3. Windows-Taste, `freelight` tippen, Enter. Ab- und Anmelden ist hier nicht nötig.

## 4. Ausprobieren

Steck den Empfänger ein und drück eine Taste am Spotlight. „Nicht verbunden“ verschwindet. Öffne deine Präsentation mit LibreOffice.

| Das tust du | Das solltest du sehen |
|---|---|
| Action (Spotlight 2), sonst F5 | Die Präsentation startet. Action beendet sie auch |
| Weiter, Zurück | Es blättert sofort |
| Highlight leicht halten und schwenken | Der Lichtkreis folgt der Hand **ohne Ruckeln und ohne Verzögerung** |
| Highlight fest drücken (Spotlight 2) | Ein Laserpunkt |
| Unter „Tasten“ die Lupe wählen, dann halten | Eine runde Lupe. Unter KDE wird ihr Bild nur zweimal in der Sekunde erneuert |
| Dasselbe mit dem Stift | Ein roter Strich ohne Ecken, auch bei schnellen Bewegungen. Esc löscht ihn |
| Loslassen | Das Bild ist wieder hell, der Mauszeiger ist da |

Wenn möglich, auch mit Beamer oder zweitem Bildschirm, erst gespiegelt, dann erweitert: Der Lichtkreis liegt nur auf einem Bild, und gespiegelt wird
es nicht doppelt so dunkel. Dann dasselbe mit dem Spotlight 1.

**Falls etwas hängen bleibt:** Drück Esc. Sonst tippe im Terminal `freelight --quit`, oder schalte den Rechner aus. Kaputtgehen kann nichts.

## 5. Das Protokoll mitnehmen

**Vor dem Ausschalten**, danach ist es weg: In Freelight unter „Hilfe“ auf „Protokoll zeigen“ klicken („Help“, „Show the log“). Zieh `freelight.log`
auf den zweiten Stick, gib der Datei dort einen neuen Namen, etwa `ubuntu.log`, und wirf den Stick aus. Was du tippst, steht nicht darin.

Schreib dir dazu auf, welcher Rechner und welche Grafik es war, was geruckelt hat und was anders war als in der Tabelle. Dann herunterfahren
und beide Sticks abziehen. Windows startet wieder wie immer.
