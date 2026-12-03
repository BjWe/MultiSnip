# MultiSnip

Schlankes Windows-Snipping-Tool in C++ mit nackter Win32-API. Ausschnitte werden
pro Tab untereinander zu einem Verlauf gestapelt, bleiben einzeln verwaltbar und
lassen sich als ein Gesamtbild kopieren oder als PNG speichern.

## Installieren

Fertige Pakete liegen unter [Releases](https://github.com/BjWe/MultiSnip/releases):

| Datei | Wofür |
|---|---|
| `MultiSnip-<version>-x64.msi` | Installer für 64-Bit-Windows (empfohlen) |
| `MultiSnip-<version>-x86.msi` | Installer für 32-Bit-Windows |
| `MultiSnip-<version>-x64.exe` | Einzelne EXE, portabel, ohne Installation |

Das MSI installiert nach `%ProgramFiles%\MultiSnip`, legt eine Verknüpfung im Startmenü an,
beendet eine noch laufende Instanz und ersetzt eine ältere Installation. Deinstalliert wird über
„Apps & Features“; `%LocalAppData%\MultiSnip` mit Einstellungen und Ausschnitten bleibt dabei
erhalten. Still installieren geht mit `msiexec /i MultiSnip-<version>-x64.msi /qn`.

Über [Chocolatey](https://community.chocolatey.org/packages/multisnip) geht es auch, sobald das
Paket die Moderation des Community-Repositorys durchlaufen hat:

```bash
choco install multisnip
```

Das Paket lädt das passende MSI aus dem GitHub-Release und prüft dessen SHA256-Summe.

Über [winget](https://learn.microsoft.com/windows/package-manager/) ebenso, sobald das Paket in
`microsoft/winget-pkgs` aufgenommen ist:

```bash
winget install BjWe.MultiSnip
```

Auch dieses Paket holt nur das MSI aus dem Release und prüft die Summe.

Vorausgesetzt wird Windows 10 ab Version 1809 (Build 17763); die Texterkennung braucht
zusätzlich ein Windows-Sprachpaket mit OCR. Die Pakete sind nicht signiert, darum zeigt Windows
beim ersten Start gegebenenfalls einen SmartScreen-Hinweis.

## Bauen

Visual Studio 2022 oder neuer mit Windows 10 SDK (ab 10.0.17763, wegen der C++/WinRT-Header für
die OCR). Keine weiteren Abhängigkeiten.

```bash
msbuild MultiSnip.sln -p:Configuration=Release -p:Platform=x64
```

Für 32-Bit `-p:Platform=x86`. Die EXE liegt danach unter `bin\<Platform>\Release\MultiSnip.exe`
(Release ist statisch gegen die CRT gelinkt, es wird keine VC-Redistributable gebraucht).
Das Projekt gibt kein Toolset vor, es nimmt das der benutzten Visual-Studio-Version;
mit `-p:PlatformToolset=v143` lässt sich eines erzwingen.

### MSI bauen

```bash
powershell -ExecutionPolicy Bypass -File installer/build-msi.ps1 -Platform x64,x86
```

Das Skript holt sich beim ersten Lauf das [WiX-3.14-Toolset](https://github.com/wixtoolset/wix3)
nach `build\.tools\wix3` (braucht kein .NET SDK und keine Installation), übersetzt die Solution
und legt die Pakete als `dist\MultiSnip-<version>-<platform>.msi` ab. `-SkipBuild` überspringt
das Übersetzen, wenn die EXE schon vorliegt. Die Version kommt dabei wie überall sonst aus
`src/resource.h`.

Das Paket selbst ist in [installer/MultiSnip.wxs](installer/MultiSnip.wxs) beschrieben
(Per-Machine-Installation, Lizenz- und Zielordner-Dialog, Startmenü-Verknüpfung, Major-Upgrade).

### Chocolatey-Paket bauen

```bash
powershell -ExecutionPolicy Bypass -File choco/build-choco.ps1
```

Das Paket enthält keine Binärdateien, es lädt die MSIs zur Installationszeit aus dem
GitHub-Release. Darum muss das Release schon veröffentlicht sein: das Skript holt sich die
SHA256-Summen der beiden MSIs über die GitHub-API (Feld `digest`, es lädt dafür nichts herunter),
schreibt Version und Summen in [choco/multisnip.nuspec](choco/multisnip.nuspec) und
[choco/tools/chocolateyinstall.ps1](choco/tools/chocolateyinstall.ps1) und packt
`dist\multisnip.<version>.nupkg`. Danach:

```bash
choco install multisnip --source dist --yes
choco push dist\multisnip.<version>.nupkg --source https://push.chocolatey.org/
```

Für `choco push` wird ein API-Key von [community.chocolatey.org](https://community.chocolatey.org)
gebraucht (`choco apikey`).

Deinstallieren übernimmt Chocolateys Auto-Uninstaller über das MSI, ein eigenes Skript dafür gibt
es nicht. Dafür braucht Chocolatey den Registry-Schnappschuss, den es bei der eigenen Installation
anlegt (`.registry` unter `C:\ProgramData\chocolatey\.chocolatey\multisnip.<version>\`). Wer
MultiSnip vorher per MSI von Hand installiert hat, bekommt den nicht: `choco uninstall` meldet dann
`Skipping auto uninstaller - No registry snapshot`, nimmt nur die Paketregistrierung weg und
**meldet trotzdem Erfolg**. In dem Fall die Handinstallation vorher über „Apps & Features“
entfernen und danach per `choco install` installieren.

### Winget-Paket

Für jede neue Version stellt [.github/workflows/winget.yml](.github/workflows/winget.yml) von
selbst einen Pull Request gegen `microsoft/winget-pkgs`. Einmalig gebraucht werden dafür ein Fork
von `microsoft/winget-pkgs` unter demselben Konto und ein Repository-Secret `WINGET_TOKEN` mit
einem klassischen Token (Scopes `public_repo` und `workflow`; feingranulare Token kann die Action
nicht). Eingereicht wird nur `*.msi` – die portablen EXEs im Release sind keine Installer, und der
vorgegebene Suchausdruck der Action würde sie mitnehmen.

Die Action baut die Manifeste aus der vorigen Version, sie greift also erst ab der zweiten. Die
erste Fassung eines Pakets muss von Hand eingereicht werden, dafür gibt es
[winget/build-winget.ps1](winget/build-winget.ps1):

```bash
powershell -ExecutionPolicy Bypass -File winget/build-winget.ps1
winget validate --manifest winget\manifests\<version>
```

Das Skript holt die SHA256-Summen wie das Chocolatey-Skript aus dem Release, lädt zusätzlich die
beiden MSIs und liest deren `ProductCode` aus der MSI-Datenbank: `installer/MultiSnip.wxs` setzt
`Product Id="*"`, der Code wird also bei jedem Build neu gewürfelt, ist für x64 und x86
verschieden und steht in keiner Quelldatei. Der `UpgradeCode` ist dagegen fest. Die drei Manifeste
landen unter `winget/manifests/<version>/` und gehören in einem Fork nach
`manifests/b/BjWe/MultiSnip/<version>/`. Im Repository liegt nur die erste Einreichung; alles
Weitere entsteht in winget-pkgs selbst.

### Release

[.github/workflows/build.yml](.github/workflows/build.yml) baut EXE und MSI für x64 und x86 bei
jedem Push. Ein Tag `v<version>` löst [release.yml](.github/workflows/release.yml) aus: der
Workflow prüft, dass der Tag zu `APP_VERSION_STR` in `src/resource.h` passt, baut beide
Plattformen und hängt MSIs und EXEs an ein GitHub-Release. Ist das Release veröffentlicht und
kein Vorab-Release, läuft danach [winget.yml](.github/workflows/winget.yml) und reicht die Version
bei winget ein; das Chocolatey-Paket wird weiter von Hand gebaut und gepusht.

```bash
git tag v1.1.0 && git push origin v1.1.0
```

## Bedienung

| Aktion | Wie |
|---|---|
| Neuer Ausschnitt | Hotkey (Standard `Strg+Druck`), Knopf „Neuer Snip“, Tray-Menü, `Strg+N` |
| Verzögerung des Tabs | Pfeil am Split-Button „Neuer Snip“ (0 bis 10 s) oder Tray-Menü; gilt pro Tab. Während der Wartezeit zeigt eine Karte den Countdown; Hotkey erneut oder Klick auf die Karte bricht ab |
| Füllfarbe / Rand / Abstand des Tabs | Farbfeld und Spinner rechts in der CommandBar (Umschalt: 10er-Schritte) |
| Nach dem Snip kopieren | Pro Tab: Nichts / nur der neue Ausschnitt / Gesamtbild des Tabs. Umschalten im Split-Button-Menü, im Tray-Menü oder in den Einstellungen (dort auch die Vorgabe für neue Tabs). Die Statuszeile bestätigt das Kopieren |
| Auswahl abbrechen | `Esc`, Rechtsklick, zu kleine Auswahl, Fokusverlust |
| Ausschnitt ausblenden | Checkbox in der Steuerleiste |
| Ausschnitt ersetzen | Knopf „Ersetzen“ (Capture im Ersetzen-Modus, gleiche Datei) |
| Ausschnitt löschen | „x“ in der Steuerleiste (Task-Dialog mit „Nicht mehr nachfragen“) |
| Ausschnitt drehen | Die beiden Drehknöpfe in der Kartenleiste (gespiegeltes Symbolpaar: links und rechts herum) oder das „…“-Menü. Gedreht werden das PNG, der Zuschnitt und die Ebenen, in 90°-Schritten verlustfrei – viermal klicken ist wieder der Anfang |
| Ausschnitt duplizieren | „…“-Menü in der Kartenleiste. Die Kopie landet direkt hinter dem Original, mit Zuschnitt und Ebenen, als eigene PNG-Datei |
| Drucken | Knopf „Drucken“ in der Befehlsleiste für den ganzen Tab, oder „…“-Menü einer Karte für einen einzelnen Ausschnitt. Ein Dialog fragt Drucker, Papierformat, Seiten, Größe, Ausrichtung, Platzierung auf dem Blatt und Anzahl und zeigt eine Vorschau; die Formate kommen vom Druckertreiber. Die Auswahl bleibt als Vorgabe erhalten |
| Umsortieren | Ausschnitt mit der Maus ziehen, Einfügemarker zeigt das Ziel |
| Ausschnitt beschriften | Stift-Symbol auf der Karte oder Doppelklick öffnet den Editor (siehe unten) |
| Gesamtbild kopieren | „Kopieren“ oder `Strg+C` (CF_DIB + PNG in der Zwischenablage) |
| Einzelnen Ausschnitt kopieren | Kopieren-Symbol in der Kartenleiste (links vom Stift), mit Ebenen, Originalpixel |
| Text erkennen (OCR) | „A“-Symbol in der Kartenleiste: Windows-Texterkennung im Hintergrund, danach ein Dialog mit dem Text zum Nachbearbeiten und „Alles kopieren“ (nichts wird gespeichert). Braucht ein Windows-Sprachpaket mit Texterkennung |
| Ausschnitt zuschneiden | Werkzeug „Zuschneiden“ (`C`) im Editor: Rechteck aufziehen. Das PNG bleibt unverändert, der Zuschnitt steht als `Crop=l,t,r,b` in der `tab.ini`; Vorschau, Gesamtbild, Einzelkopie und OCR zeigen nur den Zuschnitt. „Zuschnitt aufheben“ in der Editor-Leiste |
| Gesamtbild speichern | „Speichern als PNG…“ oder `Strg+S` |
| Als PDF exportieren | Knopf „PDF“ in der Befehlsleiste. Ein Dialog fragt, ob **ein Ausschnitt pro Seite** oder **alles auf eine Seite** soll, ob die Seiten **A4** (Bild mit 10 mm Rand eingepasst, Querformat automatisch) oder **die Bildgröße** haben (1 px = 1/96 Zoll), und ob als **PDF/A-1b** ausgezeichnet wird. Die Auswahl bleibt als Vorgabe erhalten |
| Tab anlegen / umbenennen | „+“ bzw. Doppelklick auf den Tab, `F2`, Knopf „Umbenennen“ |
| Tab wechseln | Klick, `Strg+Tab` / `Strg+Umschalt+Tab`; passen nicht alle Tabs in die Leiste, listet „…“ rechts alle auf |
| Zoom der Vorschau | `Strg+Mausrad`, `Strg++`/`Strg+-`, `Strg+0`, Knöpfe in der Statuszeile |
| Scrollen | Mausrad senkrecht, `Umschalt+Mausrad` waagerecht (breite Ausschnitte), Scrollbalken rechts und unten |
| Fenster schließen | versteckt standardmäßig nur im Tray; Beenden über das Tray-Menü. Unter „Einstellungen → Schließen versteckt im Tray“ abschaltbar, dann beendet das Kreuz das Programm. Das Tray-Symbol bleibt in beiden Fällen |

### PDF im Einzelnen

Die Bilder gehen verlustfrei hinein. PDF kennt unter `/FlateDecode` mit `/Predictor 15` dieselben
Zeilenfilter wie PNG, darum wird der IDAT-Strom eines von GDI+ erzeugten PNG unverändert
eingebettet – ohne Umkodieren und ohne Kompressionsbibliothek. Screenshot-artige Inhalte
schrumpfen dabei stark (3,6 MB Pixel → 34 KB).

Jedes PDF trägt Titel (der Tab-Name), Erstellungsdatum, Produzent und eine Dokumentkennung.
Beim Öffnen passt der Reader die lange Einzelseite auf die Breite ein, A4-Seiten ganz.

`PDF/A-1b` ergänzt die XMP-Kennung und einen OutputIntent mit eingebettetem sRGB-Profil. Das
Profil kommt aus dem Farbprofilordner von Windows und wird nicht mitgeliefert; ist es nicht
lesbar, bricht der Export ab und sagt das – ein PDF, das PDF/A behauptet und es nicht einhält,
wäre schlimmer als keins. Die Konformität selbst ist nicht automatisch geprüft; wer sie braucht,
sollte sie einmal mit einem Validator (etwa veraPDF) gegenlesen.

Seiten jenseits der PDF-Grenze von 14400 Punkten (200 Zoll) werden gleichmäßig verkleinert; ein
sehr langer Stapel bleibt also eine Seite, nur kleiner.

### Drucken im Einzelnen

Die Papierformate kommen aus dem Druckertreiber (`DeviceCapabilities`), nicht aus einer festen
Liste. Ein Etikettendrucker meldet so seine eigenen Formate – beim Test meldete ein Brother
QL-570 53 Stück, von `17mm x 54mm` bis `62mm x 100mm`.

**Jede Abfrage am Drucker läuft in einem eigenen Thread.** `EnumPrinters`,
`DeviceCapabilities`, `CreateDC` und `StartDoc` fragen den Treiber und können bei einem
abgemeldeten Netzwerkdrucker oder einem Gerät im Standby sekundenlang hängen; genau daran friert
andere Software ein. Der Dialog geht sofort auf, zeigt „Drucker werden gesucht …“ und füllt sich
nach, sobald Antworten eintreffen. Zum Vergleich auf einem Testrechner: die Formatliste eines
umgeleiteten Etikettendruckers brauchte 359 ms, die von „Microsoft Print to PDF“ 1406 ms – so
lange hätte das Fenster sonst gestanden. Wer den Drucker wechselt, während eine alte Antwort noch
unterwegs ist, bekommt sie nicht mehr untergeschoben: jede Abfrage trägt eine laufende Nummer,
veraltete Antworten werden verworfen. Die Threads werden nie eingesammelt; damit ein hängender
Thread beim Beenden nichts mehr anfassen kann, teilt sich das Modul keinen Zustand.

Größe und Ausrichtung:

* **Einpassen** streckt das Bild so weit, dass es die Seite in einer Richtung ganz ausfüllt, und
  hält dabei das Seitenverhältnis. Ein kleines Etikettenbild wird dafür auch vergrößert.
* **Originalgröße** rechnet 1 px = 1/96 Zoll. Passt das nicht auf die Seite, wird gleichmäßig
  verkleinert statt abgeschnitten.
* **Fester Faktor** nimmt die Prozentzahl aus dem Eingabefeld, bezogen auf die Originalgröße.
  Hier wird *nicht* verkleinert: wer eine Zahl nennt, bekommt sie. Läuft das Bild dabei über das
  Blatt hinaus, sagt es die Vorschau und rahmt die Seite rot ein.
* **Automatisch** dreht das *Bild* um 90°, wenn es dann größer auf die Seite passt – nicht die
  Seite. Das kommt auch mit Etikettendruckern zurecht, die `dmOrientation` ignorieren.
  „Hochformat“ und „Querformat“ setzen stattdessen die Ausrichtung im Treiber.

**Platzierung** legt fest, wo das Bild auf dem Blatt sitzt: waagerecht links, mittig oder rechts,
senkrecht oben, mittig oder unten. Auf einer breiten Etikettenrolle ist der linke Anschlag oft
das, was man will.

Die **Vorschau** rechts im Dialog zeigt Seite 1 auf dem gewählten Blatt und darunter das
tatsächliche Maß in Millimetern samt wirksamem Faktor. Sie aktualisiert sich bei jeder Änderung.
Gerechnet wird mit derselben Funktion wie beim Druck (`Print_Plan`), nur in 1/100 mm statt in
Gerätepunkten – zwei getrennte Rechnungen würden mit der Zeit auseinanderlaufen und die Vorschau
etwas anderes zeigen, als hinterher aus dem Drucker kommt. Das Blattmaß stammt aus dem gewählten
Format, also vom Treiber; der nicht bedruckbare Rand steckt nicht darin, für „wo sitzt es“ macht
das nichts aus. Ist noch kein Format gewählt und meldet der Treiber auch keine Vorgabe – der
Brother QL-570 tut das nicht –, nimmt die Vorschau A4 an und sagt es. Gebaut wird nur die erste
Seite, einmal, und gleich verkleinert: eine Gesamtseite kann sehr hoch werden.

Es wird bewusst **nicht geglättet** (`COLORONCOLOR`): Strichcodes auf einem Etikett bleiben so
scharf, statt beim Skalieren zu grauem Matsch zu verlaufen. Mehrere Exemplare druckt MultiSnip
selbst nacheinander, statt sich auf `dmCopies` zu verlassen, das manche Treiber ignorieren.


## Tastaturnavigation

| Taste | Wirkung |
|---|---|
| `Tab` / `Umschalt+Tab` | Fokus durch alle Bedienelemente (Tabs, CommandBar, Karten, Statuszeile, Einstellungen, Editor); ein Akzentring zeigt den Fokus, ein Mausklick blendet ihn aus |
| `Enter` | fokussiertes Element auslösen; auf einer Karte: Editor öffnen |
| `Leertaste` | wie Enter; auf einer Karte: Sichtbarkeit umschalten |
| `↑` / `↓` | mit Fokus auf einer Karte: zur vorigen/nächsten Karte (scrollt mit); in Einstellungen/Editor: Fokus bewegen; sonst scrollen |
| `Strg+↑` / `Strg+↓` | fokussierte Karte nach oben/unten verschieben |
| `←` / `→` | Spinner ändern, Schalter umschalten, Zoom, Tab-Leiste durchlaufen |
| `Entf` | fokussierte Karte löschen bzw. fokussierten Tab schließen |
| `Strg+C` | mit Fokus auf einer Karte: nur diesen Ausschnitt kopieren, sonst das Gesamtbild |
| `F2` | fokussierten Tab umbenennen |
| `Esc` | Fokusring ausblenden, danach wie bisher (Seite verlassen, Drag abbrechen) |

## Editor (Ebenen und Werkzeuge)

Jeder Ausschnitt kann beliebig viele Ebenen mit Vektor-Formen tragen. Das PNG bleibt unverändert,
die Formen liegen in `<png>.ann.ini` und werden in Vorschau, Zwischenablage und Export mitgerendert.

| Werkzeug | Taste | Hinweis |
|---|---|---|
| Auswählen / Verschieben | `V` | Form anklicken, ziehen; `Entf` löscht; Farbe/Stärke-Klick ändert die Auswahl |
| Stift | `P` | Freihand |
| Marker | `M` | breit, halbtransparent |
| Linie / Pfeil | `L` / `A` | `Umschalt` rastet auf 0°, 45°, 90° |
| Rechteck / Ellipse | `R` / `E` | `Umschalt` erzwingt Quadrat / Kreis |
| Text | `T` | klicken, tippen (`Strg+V` fügt eine Zeile ein), `Enter` übernimmt, `Esc` verwirft |
| Nummer | `N` | fortlaufender Zähler. Der Spinner in der Editor-Leiste stellt die nächste Nummer ein; ist eine Marke ausgewählt, ändert er deren Nummer (`+` / `−` auf der Tastatur ebenso). Ob je Ausschnitt oder durch den ganzen Tab gezählt wird, steht pro Tab in den Einstellungen |
| Zuschneiden | `C` | Rechteck aufziehen; der Editor zeigt immer das ganze Bild, der Bereich außerhalb ist abgedunkelt. Ebenen liegen auf dem ungecroppten Bild und werden am Zuschnittrand abgeschnitten |

Der Name des Werkzeugs unter dem Mauszeiger erscheint in der Statuszeile. Rechteck und Ellipse
werden an ihrer Kontur getroffen, Formen darin bleiben auswählbar.
Acht Standardfarben (`1`–`8`), drei Strichstärken, `Strg+Z` / `Strg+Y`, `Strg+Mausrad` zoomt,
`Umschalt+Mausrad` scrollt waagerecht. Ebenen: anlegen, ausblenden, verschieben, löschen,
Doppelklick benennt um. Gezeichnet wird immer in der markierten Ebene.

## Datenablage

`%LocalAppData%\MultiSnip\` (lokal, damit Roaming-Profile und Sync-Clients die Screenshots nicht
mitschleppen; ein Ordner aus älteren Versionen unter `%AppData%` wird beim ersten Start verschoben).

- `MultiSnip.ini` – `[Defaults]` (Füllfarbe, Paddings, Verzögerung, Mauszeiger, Hotkey,
  Dashboard, Verhalten beim Schließen, Lösch-Nachfrage, Sprache, Nummern-Zählbereich, PDF-Export, zuletzt benutzter
  Drucker samt Papierformat und Druckeinstellungen) und `[State]`
  (letzter Tab, Fensterposition).
- Pro Tab ein Ordner mit GUID-Namen: `tab.ini` (Titel, Reihenfolge, Farbe, Paddings, Verzögerung,
  Nummern-Zählbereich, Scroll, Snippet-Liste mit Datei/Sichtbarkeit/Position) plus die
  PNG-Dateien. Ein neuer Tab erbt Farbe, Paddings, Verzögerung und Zählbereich aus `[Defaults]`
  und lebt danach eigenständig.

Alle INI-Dateien sind UTF-16 und werden atomar (tmp + rename) in einem Zug geschrieben, PNGs ebenso.
Beim Start werden nur Metadaten und PNG-Größen gelesen; die Bilder selbst lädt die App nur für den
aktiven Tab in den Speicher. Ein gerade nicht lesbares PNG (gesperrt, fehlend, defekt) bleibt als
Platzhalter in der Liste und wird beim nächsten Tab-Wechsel erneut versucht; es geht nicht verloren.
Schlägt das Schreiben eines PNG fehl (Platte voll, Ordner gesperrt), bleibt der Ausschnitt im Speicher,
die Statuszeile zählt ihn als „noch nicht gespeichert“, und jedes spätere Speichern des Tabs versucht es erneut.
Die Fensterlage wird samt DPI gespeichert und beim Start an den Zielmonitor angepasst.
Die App startet auch ohne jede Datei; fehlende Werte kommen aus fest eincodierten Vorgaben.

## Optik

Die GUI ist komplett selbst gezeichnet, orientiert sich aber am Fluent Design von Windows 11:
Mica-ähnlicher Hintergrund, Karten mit feinem Strich, TabView-Tabs, CommandBar, Fluent-Toggle,
Checkbox und Akzentfarbe. Helles und dunkles Design („Automatisch“ folgt der Windows-Einstellung,
in den Einstellungen umschaltbar; die Titelleiste wird per DWM mitgefärbt). Symbole kommen als
Unicode-Glyphen aus „Segoe Fluent Icons“ (Windows 11), Fallback „Segoe MDL2 Assets“ (Windows 10);
fehlt ein Glyph in beiden, wird ein Textzeichen gezeichnet. Die Quellen werden mit `/utf-8` übersetzt.
Die Versionsnummer steht nur in `src/resource.h` (Ressource und About-Seite).

## Sprachen

Deutsch, Englisch und Spanisch. Standard ist „Automatisch“ (folgt der Windows-Anzeigesprache,
sonst Englisch); die Auswahl steht oben in den Einstellungen und wird als `Language` in der
globalen INI gespeichert. Alle Texte liegen in einer Tabelle in [src/Lang.cpp](src/Lang.cpp);
eine weitere Sprache ist eine zusätzliche Spalte plus ein Eintrag im Auswahlschalter.

## Lizenz

MultiSnip ist freie Software unter der MIT-Lizenz (siehe `LICENSE`).
Quellcode: https://github.com/BjWe/MultiSnip

## Quellstruktur

| Datei | Inhalt |
|---|---|
| `src/Model.*` | Datenmodell (Tabs, Snippets), INI-Persistenz, Ordner-Scan |
| `src/Image.*` | GDI+-Init, PNG laden/speichern, Layout + Gesamtbild, Clipboard |
| `src/Pdf.*` | PDF-Export von Hand (keine Bibliothek): Seitengeometrie, Bilder verlustfrei als /FlateDecode |
| `src/Print.*` | Drucken: Druckerliste und Papierformate über Arbeitsthreads, Platzierung auf der Seite (`Print_Plan`, dieselbe Rechnung auch für die Vorschau), Ausgabe per `StretchDIBits` |
| `src/Capture.*` | Einfrieren pro Monitor, Overlay-Fenster, Auswahl, Abbruch-Routine |
| `src/Ocr.*` | Texterkennung über Windows.Media.Ocr (C++/WinRT, Arbeitsthread, Ergebnis per Fensternachricht) |
| `src/MainWindow.cpp` | Hauptfenster (selbst gezeichnet, Double Buffering), Tabs, Stapel, Drag, Zoom, Dashboard, Einstellungen, Tray, Hotkey, `wWinMain` |
| `src/Util.*` | kleine GDI-Zeichenhelfer |
| `src/app.manifest` | Per-Monitor-DPI (V2) und Common-Controls 6 (Task-Dialog) |
| `src/app.ico`, `src/resource.h` | Programmsymbol (16–256 px) und zentrale Versionsnummer |
| `installer/` | WiX-Paketbeschreibung, Lizenz für den Dialog und `build-msi.ps1` |
| `choco/` | Chocolatey-Paket: `multisnip.nuspec`, `tools/` und `build-choco.ps1` |
| `winget/` | `build-winget.ps1` und die Manifeste der ersten winget-Einreichung |
| `.github/workflows/` | Build bei jedem Push, Release beim Tag `v<version>`, winget beim Release |
