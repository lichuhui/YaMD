<div align="center">

# YaMD

**Nativer C99-Desktop-Markdown-Editor · Typora als Funktionsreferenz**

Öffnen und loslegen, Auszeichnungen blenden sich selbst aus, Dateien bleiben reines Markdown.

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · [English](README.en.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [한국어](README.ko.md) · **Deutsch** · [Français](README.fr.md) · [Español](README.es.md) · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **Frühe Entwicklungsphase (v0.3.23, Stand 2027-01-01).** Installationspakete stehen für Windows x64, macOS arm64 und Linux x86_64 bereit; Kernfunktionen zum Bearbeiten, Arbeitsbereich, Export/Import und Einstellungen sind nutzbar, In-App-Auto-Update unterstützt derzeit nur Windows. Quelltext-Bearbeitung, Layout-Referenzsnapshots, Fuzz-Tests mit 100 Mio. Eingaben und manuelle Referenzabnahme für Formeln/Diagramme (M7) sind vollständig abgeschlossen; die manuelle Prüfung mit Referenzsoftware (M9) sowie die Abnahme der Leistungs- und Stabilitätsziele für 1.0 laufen noch. Funktionen und Verhalten können sich ändern.

## Download und Installation

Die neueste Version gibt es bei [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest):

| Datei | Beschreibung |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Installer für Windows 10 1809+ / 11 x64: installiert nach `%LOCALAPPDATA%\Programs\YaMD` (ohne Adminrechte), legt Startmenü-Verknüpfung, optionale Desktop-Verknüpfung und Deinstaller an; registriert keine `.md`-Zuordnung |
| `YaMD-0.3.23-win64-portable.zip` | Windows-Portable-Version: entpacken und `yamd.exe` direkt starten |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64 (Ubuntu 20.04+ usw.): `sudo apt install ./yamd-0.3.23-Linux-x86_64.deb` installiert `/usr/bin/yamd`, `.desktop`-Eintrag und PNG/SVG-Symbole |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Linux-x86_64-Archiv: entpacken und `usr/bin/yamd` starten; enthält Desktop-Eintrag, Symbole und Dokumentation |
| `YaMD-0.3.23-macOS-arm64.dmg` | macOS 12+ Apple Silicon Disk Image: `YaMD.app` in „Programme“ ziehen; ad-hoc signiert, beim ersten Start Rechtsklick → Öffnen |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | macOS 12+ Apple Silicon Archiv: `bin/yamd` oder `YaMD.app/Contents/MacOS/yamd` starten |

Beide Windows-Pakete enthalten `vcruntime140.dll`. v0.1.0 hat keinen Updater und muss manuell auf 0.3.23 aktualisiert werden; ab 0.2.0 lassen sich Updates unter Windows in der App prüfen und installieren. Linux/macOS erfordern manuelle Downloads für Aktualisierungen; alle Release-Assets besitzen einen SHA-256-Digest zur Prüfung.

## Was ist YaMD

YaMD ist ein Desktop-Markdown-Editor, geschrieben in C99 auf Basis von [CUI](https://github.com/yappologistic/CUI). Typora 1.14.18 dient als Funktionsreferenz: Die Erfahrung „öffnen und schreiben, Auszeichnungen blenden sich aus, Dateien bleiben normale Dateien“ soll erhalten bleiben, während Startgeschwindigkeit, Speicherbedarf und Stabilität harte Anforderungen sind.

YaMD enthält keine Browser-Engine, läuft nicht im Hintergrund und sammelt keine Telemetrie. Außer dem einmaligen Herunterladen remote referenzierter Bilder in den lokalen Cache finden keine Netzwerkzugriffe statt (manuelle Update-Prüfung oder aktiviertes Auto-Update ausgenommen). Dokumente bleiben reiner Text auf der Festplatte; Layout, Cursor und Auswahl werden aus dem Quelltext abgeleitet, sodass beim Speichern keine Formatierung verloren geht.

**Für**: Menschen, die Manuskripte, Aufsätze, technische Dokumente und Wissensbasen in lokalen Ordnern schreiben; Umsteiger von Typora, die Dateien und Themes ohne Konvertierung nutzen wollen; alle, denen Startzeit und flüssiges Arbeiten mit großen Dokumenten wichtig sind.

**Nicht für**: Mobile, Web, Cloud-Synchronisation/Konten, Plugins mit nativem Code, eingebettete Skripte, Telemetrie.

## Was heute funktioniert

| Bereich | Vorhandene Funktionen |
|---|---|
| Schreiben | WYSIWYG-Bearbeitung (gerenderter / aufgeklappter / Bearbeitungszustand), Quelltextansicht, schreibgeschützter Modus; Live-Vorschau aus dem Quelltext abgeleitet; Autospeichern, Wiederherstellungs-Snapshot alle 10 s, Erkennung externer Änderungen mit Konflikthinweis vor dem Speichern, Wiederherstellung nach Absturz |
| Markdown | Alle 652 CommonMark-0.31.2-Beispiele bestehen; GFM-Tabellen, Aufgabenlisten, Durchstreichen, Autolinks, Tagfilter; Typora-Erweiterungen wie Front Matter, Callouts, Sub-/Superscript und Highlight, Emoji, Fußnoten, Inhaltsverzeichnis |
| Tabellen und Codeblöcke | Tabellen anlegen/bearbeiten, Zellnavigation, Zeilen/Spalten einfügen und löschen, Spaltenbreite ziehen, Zeilen/Spalten per Ziehen umordnen, Hover-Symbolleiste und Ziehgriffe; Syntaxhervorhebung für eingezäunte Codeblöcke (30+ eingebaute Sprachen, inkrementelle Sitzung pro Zeile und Hintergrund-Chunking, Zeilennummern, Umbruch, Spracheingabe und Vervollständigung, eigene Grammatiken und Theme-Farben) |
| Bilder | Einfügen, Größe ändern, Referenzen aktualisieren, Platzhalter bei defekten Bildern und Papierkorb-Integration; lokale und gecachte Remote-Bilder; PNG (Wuffs), JPEG (libjpeg-turbo), WebP, AVIF (dav1d), SVG (resvg), GIF/BMP/TGA; Upload-Presets und abbrechbarer Upload |
| Formeln und Diagramme | Satz von Formeln (Brüche, Wurzeln, Matrizen, Nummerierung und `\ref`) und Diagrammen (Flussdiagramme, Sequenzdiagramme), gerendert in Leseansicht, PDF-Export, Bild-Export und HTML-Export (Inline-SVG); Bearbeitungsinteraktionen noch in Arbeit |
| Dateien und Arbeitsbereich | Mehrere Tabs mit Ziehen-Umordnen, Rückfrage bei ungespeicherten Tabs, Wiederherstellen von Sitzung und Fensterzustand, Seitenleiste mit Dateibaum / Dateiliste / Gliederung / Suche / Backlinks, Schnellöffnen (`Ctrl+P`), neues Fenster, Dateibaum-Aktionen (neu/umbenennen/duplizieren/Papierkorb/Pfad kopieren/im Dateimanager zeigen), CLI `--new` / `--reopen-file` / `--new-window` |
| Export und Import | Export nach HTML, PDF, PNG/JPEG-Bild, DOCX, ODT, RTF, ePub, LaTeX, MediaWiki mit Exporteinstellungen, Hintergrundjobs und Abbruch, Auswahl-Zuschnitt, eigenem Exportmenü und Export über externe Befehle; eingebauter Import von HTML, LaTeX, DOCX, ePub, OPML, reStructuredText, Org, MediaWiki, DokuWiki, Textile |
| Anpassung und Lokalisierung | Neun Einstellungsbereiche (General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts); eigene Tastenkürzel (`keybindings.jsonc`) mit Konflikterkennung; automatische Klammerpaare und intelligente Satzzeichen; `themes/`-Theme-Dateien (CSS-Teilmenge, `<Theme>.css` → `base.user.css` → `<Theme>.user.css`-Kaskade und Hot Reload); eingebautes vereinfachtes Chinesisch und Englisch (693 Zeichenketten), Sprachpakete `<Konfigordner>/lang/<id>.json` und automatische Systemsprachenwahl |
| Automatische Updates | **Help > Check for Updates...** prüft GitHub Releases und zeigt Versionshinweise, Downloadfortschritt und Abbruch; der Installer wird gegen den SHA-256-Digest des Release-Assets geprüft und atomar gespeichert; **Restart and Install** beendet die App, installiert still und startet neu (Windows). Automatische Prüfung beim Start ist in Preferences > General aktivierbar (standardmäßig aus) |

## Automatische Updates

- Die Startprüfung ist standardmäßig aus; aktivierbar unter **Preferences > General > Check for updates automatically**. Aktiviert prüft YaMD beim Start still und meldet sich nur bei neuer Version; aktuell und Fehler bleiben unauffällig.
- Manuelle Prüfung: **Help > Check for Updates...**. Der Dialog zeigt Prüfung, aktuell, neue Version (mit Release Notes), Downloadfortschritt/Abbruch, bereit zum Neustart-Installieren sowie Fehler mit Wiederholen.
- Der Updater bevorzugt das `*setup.exe`-Asset und ignoriert die Portable-ZIP; das Release-Asset muss einen SHA-256-Digest besitzen (GitHub-Feld `digest`). Größe und SHA-256 werden nach dem Download geprüft; bei Fehlern bleibt die alte Datei unangetastet. Releases ohne Digest werden abgelehnt.
- Die stille Installation übernimmt ein separates PowerShell-Hilfsskript: Es wartet auf das Ende des aktuellen Prozesses, installiert mit `/S` und startet `%LOCALAPPDATA%\Programs\YaMD\yamd.exe` neu. macOS/Linux-Builds melden die Plattform als nicht verfügbar.

## Plattformen und Anforderungen

| Plattform | Status |
|---|---|
| Windows 10 1809+ / 11 x64 | Installer und Portable-Paket; vollständiges Bearbeiten, Export, Import und Auto-Update |
| macOS 12+ (Apple Silicon) | `.dmg` und `.tar.gz` (`.app`-Bundle mit icns-Symbol); vollständiges Bearbeiten, Export und Import; kein In-App-Auto-Update |
| Linux x86_64 (Ubuntu 20.04+) | `.deb` und `.tar.gz` (Desktop-Eintrag und Symbole); vollständiges Bearbeiten, Export und Import; kein In-App-Auto-Update |

## Qualität und Verifikation

- Testsuite: lokal `yamd_tests` **533 Fälle / 44.012 Prüfungen, alle bestanden** (Zahlen ändern sich im Verlauf der Entwicklung).
- Parsing: CommonMark 0.31.2 **652/652**; UAX-#29-Graphemtests; 10 Mio. Text-Fuzz-Iterationen und 1 Mio. Edit-Modell-Fuzz-Iterationen; 24-Stunden-ASan-Soak (kumuliert 86.503,7 s / 163,15 Mio. Operationen, keine fehlgeschlagenen Prüfungen, keine Sanitizer-Meldungen).
- Leistung: numerische Schwellen für Warmstart, erstes Bild, Bearbeiten/Öffnen/Speichern großer Dokumente, Export und Scrollen; Messwerkzeuge und Baselines in `tools/bench/` und `tests/data/`.
- CI: Windows MSVC, Linux GCC/Clang und macOS Clang bauen und testen, dazu Sanitizer-Builds und Leistungsschwellen; der Release-Workflow baut, prüft und lädt Desktop-Pakete für alle drei Plattformen zu GitHub Releases hoch.

Dies sind aktuelle Aufzeichnungen des Arbeitsbereichs; die 1.0-Abnahmekriterien und Belege stehen in [docs/05-nfr.md](docs/05-nfr.md) und `docs/verification/`.

## Designprinzipien

1. **Dateien sind die Daten.** Dokumente bleiben reiner Text auf der Festplatte; keine private Datenbank, keine Änderungen an Inhalten, die nicht verlangt wurden.
2. **Der Quelltext ist die einzige Wahrheit.** Layout, Cursor und Auswahl leiten sich aus Quelltext-Offsets ab; jede Aktion ist eine widerrufbare Quelltext-Änderung; Speichern verliert keine Formatierung.
3. **Benutzerdateien niemals verlieren oder beschädigen.** Datensicherheit vor Funktion, Funktion vor Leistung, Leistung vor Optik.
4. **Nie warten lassen.** Öffnen, Tippen, Scrollen und Suche stocken nicht mit wachsendem Dokument; unerledigte Arbeit wird in Stücke zerlegt und in den Hintergrund verlagert.
5. **Das System nicht belasten.** Kein Hintergrundprozess, keine Systemeinstellungen; nur nötige lokale Dateizugriffe und ausdrückliche Netzwerkaktionen.
6. **Gemessen heißt fertig.** Jede Funktion hat Abnahmetests, jede nichtfunktionale Anforderung eine numerische Schwelle.

## Architektur

```text
UI-Schicht          shell · editor · render · ui_cui        (einzige Schicht mit CUI-Aufrufen)
   ↓
Kernschicht         cmd · model · md · text · layout · font  (fensterlos testbar)
   ↓
Dienstschicht       file · workspace · io · search · config
   ↓
Plattformschicht    Win32 · Cocoa · X11 · Schriften · Zwischenablage
```

| Entwurf | Vorgehen | Warum wichtig |
|---|---|---|
| Quelltext als einzige Wahrheit | Dokumentmodell speichert nur Quelltext; Layout, Cursor und Auswahl werden aus Offsets abgeleitet | Kein Formatverlust beim Speichern; Rückgängig ist eine Quelltexttransaktion; direkt kompatibel mit Typora-Dateien |
| Piece Table + geordneter Zeilenindex | Original- und eingefügter Text als Stücke; Zeilenindex nach Bearbeitungen lazy neu aufgebaut | Bearbeiten verschiebt nicht das ganze Dokument; Zeilensuche in großen Dateien logarithmisch |
| Viewport-Satz | Nur Blöcke nahe dem Viewport werden geparst, gesetzt und gezeichnet; der Rest nutzt geschätzte Höhen | Arbeitsaufwand pro Bild entkoppelt von der Dokumentlänge |
| Inkrementelles Parsen und Hervorheben | Nur geänderte Blöcke werden anhand des Bereichs neu geparst; Code-Hervorhebung blockweise inkrementell und im Hintergrund zerlegt | Eingabelatenz wächst nicht mit der Dokumentgröße |
| C99 + CUI | CUI für Fenster, Menüs und Tabs; Satz, Editor und Parser selbst entwickelt | Kein Chromium/Node; kontrollierter Startpfad und Absturzfläche |
| Atomares Speichern | Temporärdatei im selben Ordner → schreiben → atomar ersetzen; periodischer Wiederherstellungs-Snapshot | Unterbrechungen beschädigen die Originaldatei nicht |
| Testbare Architektur | Kernschicht ruft kein CUI; Tests speisen Eingaben ein, lesen Zeichnungen und fotografieren versteckte Fenster | Spezifikationstests, Fuzzing und CI-Schwellen laufen automatisch |

Drittanbieter-Komponenten sind in `third_party/` festgelegt; Versionen, Lizenzen und Build-Ziele stehen in [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Roadmap

| Meilenstein | Status |
|---|---|
| M0 Basis · M1 Textkern · M2 Markdown-Parsing | Abgeschlossen (M1 Funktion und Verifikation fertig, finale Abnahme ausstehend) |
| M3 Satz/Rendering · M4 WYSIWYG · M5 Dateien/Arbeitsbereich · M6 Tabellen/Code/Bilder/Einstellungen | Hauptteil fertig: Textsatz und Bildrendering, Bearbeitungszustandsautomat, Befehls- und IME-Commit-Pfad, Datei-/Arbeitsbereichsschleifen, Tabellen/Code-Hervorhebung/Bildinteraktion, neun Einstellungsbereiche und i18n |
| M7 Formeln/Diagramme · M8 Bearbeitungseffizienz | M7 Satzkern, Quelltext-Bearbeitung mit Live-Vorschau, Fehlerhinweise, 300/60-Referenz-Snapshots, 100 Mio. Fuzz-Iterationen und manuelle Referenzabnahme vollständig fertig. M8 Klammerpaare und intelligente Satzzeichen fertig |
| M9 Import/Export · M10 Anpassung | Neun Exportformate (inkl. Bild), zehn eingebaute Importformate, Export über externe Befehle, eigene Tastenkürzel, UI-Sprachen und Sprachpakete fertig; M9 manuelle Prüfung mit Referenzsoftware läuft |
| M11 Härtung und Release | Windows-Installer/Portable, macOS `.app`/`.dmg`, Linux `.deb`/`.tar.gz`, App-Symbol/About-Dialog und Windows-In-App-Auto-Update fertig; Linux/macOS-Auto-Update und restliche Härtung ausstehend |

## Bauen und starten

### Abhängigkeiten

- CMake 3.20 oder neuer
- C99-Compiler: MSVC 2022, GCC oder Clang
- Rust 1.89+ und Cargo: baut die statische C-ABI von resvg (`third_party/resvg-capi`)
- Linux: iconv (in glibc enthalten)
- Kein NASM/Meson/pkg-config: dav1d wird aus C-Quellen gebaut, libjpeg-turbo deaktiviert SIMD und nutzt seinen ExternalProject-Build
- Tests brauchen eine chinesische Systemschrift: Microsoft YaHei unter Windows, PingFang unter macOS; minimales Linux installiert `fonts-wqy-microhei` oder `fonts-noto-cjk`
- CUI und alle Bilddecoder sind in `third_party/` festgelegt; keine separate Installation oder Netzverbindung nötig

### Windows (MSVC + Ninja)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux / macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Starten

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Mit Ninja unter Windows liegt das Programm unter `build\bin\yamd.exe`; bei Multi-Config-Generatoren (z. B. Visual Studio) unter `build\bin\RelWithDebInfo\yamd.exe`.

Auf unruhigen Rechnern hält `YAMD_TEST_TIMING=0` die Bildzeit-Ausgabe bei, verzichtet aber auf P99-/Dropped-Frame-Urteile; `-DYAMD_BENCH_GATE=OFF` schaltet Leistungsschwellen ab, `-DYAMD_SANITIZE=ON` erzeugt Sanitizer-Builds.

## Konfigurationsorte

- Konfiguration: `%APPDATA%\YaMD\config.jsonc` (Linux/macOS: `$XDG_CONFIG_HOME/yamd/config.jsonc` oder `~/.config/yamd/config.jsonc`; `YAMD_CONFIG` überschreibt)
- Sprachpakete: `<Konfigordner>/lang/<id>.json`
- Themes: `<Konfigordner>/themes/`
- Bildcache: standardmäßig `<Konfigordner>/cache/images/`; änderbar in den Einstellungen oder über `image_cache_dir`
- Heruntergeladene Update-Installer: `<Konfigordner>/updates/`

## Projektstruktur

```text
src/
  core/       Textkern, Dokumentmodell, Markdown-Parser, Befehlstabelle, Satz, Schriften, Formeln und Diagramme
  service/    Datei-E/A, Einstellungen, Themes, Syntaxhervorhebung, Bilddecodierung/-cache, Import/Export, Updater und SHA-256
  shell/      UI: Fenstershell, Canvas-Editor, Update-Dialog, Einstellungen
  app/        App-Lebenszyklus, Tabs, Arbeitsbereich und Hintergrundaufgaben
  support/    Speicherpools, Uhr, Logging, Pfad- und Plattformhilfen
tests/        Unit-, Integrations-, Spezifikations- und Interaktionstests mit Fixtures
  data/       CommonMark 0.31.2, UAX #29, Leistungs-Baselines
tools/        Benchmarks, Datensätze, Fuzzing, Release-Paketierung (NSIS) und Mutationssuiten
third_party/  CUI 1.6.0 und Bilddecoder (feste Versionen)
docs/         Produkt, Funktionsmatrix, Interaktion, Architektur, NFR, TDD, Risiken und Verifikationsberichte
```

## Dokumentation

| Dokument | Inhalt |
|---|---|
| [01 Produktumfang](docs/01-product-scope.md) | Zielgruppe, Umfang, Nicht-Ziele, dokumentierte Unterschiede zu Typora |
| [02 Funktionsmatrix](docs/02-feature-matrix.md) | Einzelvergleich von 159 Funktionen, Prioritäten und Meilensteine |
| [03 Interaktion und Layout](docs/03-interaction-layout.md) | Fensteraufbau, Anzeigezustände, Menüs und Tastenkürzel |
| [04 Architektur und Datenmodell](docs/04-architecture.md) | Schichten, Datenmodell, Threads, CUI-Lücken, Themes und Erweiterungen |
| [05 Nichtfunktionale Anforderungen](docs/05-nfr.md) | Numerische Schwellen für Start, Latenz, Speicher, Stabilität und Sicherheit |
| [06 TDD-Plan](docs/06-tdd-plan.md) | Rot-Grün-Refactor-Folgen und Abnahmekriterien je Meilenstein |
| [07 Risiken und Prioritäten](docs/07-risks-and-priorities.md) | Prioritätsregeln, Kürzungsreihenfolge, Risiken und Gegenmaßnahmen |
| [Verifikationsberichte](docs/verification/) | Fortschritt M0–M7, Abdeckung, Leistung und Abnahmeprotokolle |

Funktions-IDs sind `FR-Bereich-Nr.`, nichtfunktionale IDs `NFR-Bereich-Nr.`, Testfall-IDs `TC-Bereich-Nr.`, Meilensteine M0–M11. Nummerierung und Testebenen siehe [06 §6.3](docs/06-tdd-plan.md).

## Mitwirken

Das Projekt ist früh und Schnittstellen sowie Dokumente ändern sich noch schnell. Vor einem Beitrag bitte [04 §4.1](docs/04-architecture.md) und [06 §6.2](docs/06-tdd-plan.md) lesen und sicherstellen:

- `ctest` läuft lokal durch;
- Fehlerbehebungen enthalten einen Test, der zuerst scheitert und danach besteht;
- die Kernschicht ruft kein CUI; neue UI-Aufrufe an CUI liegen in der `ui_cui`-Adapterschicht.

## Lizenz

YaMD steht unter der [MIT-Lizenz](LICENSE), Copyright (c) 2026 YaMD contributors. Nutzung, Veränderung und Weitergabe – auch kommerziell – sind frei, solange Kopien den Copyright- und Lizenzhinweis behalten. `third_party/cui/` ist CUI 1.6.0 (fester Commit `29d34e4`), ebenfalls MIT-lizenziert; Herkunft, Versionen und Lizenzen der übrigen Drittanbieter-Komponenten stehen in [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Referenzen

- [CUI](https://github.com/yappologistic/CUI): Fenster, Widgets, selbst gezeichnete Canvas und Testschnittstellen
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/): Abnahmereferenz für Markdown-Parsing
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0: Graphem-Cluster-Segmentierung
- [Typora-Dokumentation](https://support.typora.io/): Funktionsreferenz
