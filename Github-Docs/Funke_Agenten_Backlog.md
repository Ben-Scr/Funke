# Funke – offene Aufgaben nach Komplexität

Stand 22. Dezember 2026. **38 offene Aufgaben.** Erledigte Aufgaben stehen nur in der Git-Historie, letzter vollständiger Stand: `e51f41b7`. Bewertet wird die verbleibende Arbeit einschließlich ihrer Abnahme. Innerhalb jeder Stufe sind die IDs aufsteigend sortiert. P0–P3 geben die Dringlichkeit an. Abhängigkeiten und benötigte Geräte stehen beim Auftrag.

| Komplexität | Maßstab |
| --- | --- |
| K1 · Gering | Eine vorhandene Funktion oder einen vorbereiteten Prüfpfad mit klarem Sollwert abnehmen. |
| K2 · Mittel | Eine abgegrenzte Änderung oder einen durchgängigen Ablauf mit überschaubaren Schnittstellen und Fehlerfällen prüfen. |
| K3 · Hoch | Mehrere Systeme, Artefakte oder Zielumgebungen integrieren oder Messungen mit kontrollierten Vergleichsbedingungen auswerten. |
| K4 · Sehr hoch | Einen neuen systemübergreifenden Vertrag entwerfen, etwa für ABI, Nebenläufigkeit, Rendering, Netzwerkzustand oder Datenmigration, und seine Wechselwirkungen absichern. |

## Aufgabenübersicht

### K2 · Mittel (4 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [EDT-030](#task-edt-030) | Game UI und Text | Font-Fallbacks auf weiteren Zielplattformen im Editor und Export prüfen |
| [EDT-045](#task-edt-045) | Scripting | iOS-Exporte ohne C# vom Mono-Runtime befreien |
| [QAL-030](#task-qal-030) | Dokumentation | Unabhängigen Nutzungsbericht für die geprüften Referenzprojekte einholen |
| [QAL-031](#task-qal-031) | Auslieferung | Vorbereitete Desktop-Beta veröffentlichen und den echten Downloadweg prüfen |

### K3 · Hoch (30 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [ASSET-01](Backlog-Build-Asset-Validation.md#task-asset-01) | Auslieferung | Fehlerdarstellung und Export auf Desktop und Web abnehmen |
| [EDT-010](#task-edt-010) | Scripting | Nativen SDK-, Inspector- und Exportablauf auf sauberer Installation abnehmen |
| [EDT-041](#task-edt-041) | Editor | Drag-and-drop von Assets zu externen Anwendungen auf Linux und macOS ergänzen |
| [EDT-046](#task-edt-046) | Scripting | ScriptEngine in C#-Host und sprachneutrale Fassade trennen |
| [EDT-047](#task-edt-047) | Scripting | C#- und Bolt-Host als versionsgebundene Engine-Pakete ausliefern |
| [GFX-013](#task-gfx-013) | Beleuchtung 2D | Lichtmasken und selbstleuchtende Ausschlüsse für 2D einführen |
| [INP-007](#task-inp-007) | Input | Stabile Controllerzuordnung und Join-on-Press ergänzen |
| [INP-009](#task-inp-009) | Input | Visuellen Action-Map-Editor mit Rebindingvorschau bauen |
| [MEM-003](#task-mem-003) | Architektur und Speicher | Speicherdiagnostik auf Linux und macOS als verifizierten Weg anbieten |
| [NET-011](#task-net-011) | Networking | Relay-Anbindung als austauschbaren Verbindungsweg vorbereiten |
| [PERF-16](#task-perf-16) | Performance | Regressionsschwellen auf kontrollierter CPU-/GPU-Hardware kalibrieren |
| [PM-24](#task-pm-24) | Physik | Physikmodulvarianten auf Geräten und im Release-SDK abnehmen |
| [PRF-005](#task-prf-005) | Performance | Langzeittest für Szenen, Hot Reload und Ressourcenfreigabe einrichten |
| [QAL-008](#task-qal-008) | Plattformen | Desktop-Unterstützung mit einer reproduzierbaren Laufzeitmatrix belegen |
| [QAL-009](#task-qal-009) | Auslieferung | Installierte Editor-/SDK-/Playerabläufe ohne Source-Checkout prüfen |
| [QAL-012](#task-qal-012) | Auslieferung | Vorhandene Release-Signiergates tatsächlich verifizieren |
| [QAL-013](#task-qal-013) | Plattformen | Notarisierung exportierter macOS-Spiele als optionalen Ablauf ergänzen |
| [QAL-016](#task-qal-016) | Plattformen | iOS-Export auf einem physischen Gerät beweisen |
| [QAL-017](#task-qal-017) | Plattformen | iOS-Simulator als getrenntes, tatsächlich baubares Exportziel ergänzen |
| [QAL-018](#task-qal-018) | Plattformen | Echten WebAssembly-Export regelmäßig im Browser testen |
| [QAL-021](#task-qal-021) | Plattformen | Mono-Interpretergrenzen mit Messungen und Kompatibilitätstests quantifizieren |
| [QAL-028](#task-qal-028) | Pakete | Paketupdate-Rollback und verbleibende Plattformpfade abnehmen |
| [QAL-029](#task-qal-029) | Pakete | Lizenzinventare der tatsächlichen Artefakte und unklare Beispielprojektlizenzen klären |

### K4 · Sehr hoch (14 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [AIN-006](#task-ain-006) | KI und Navigation | Behavior-Tree-Assets und visuellen Debugger ergänzen |
| [GFX-003](#task-gfx-003) | Audio | Native Mixer-Busse und eine kleine DSP-Effektkette ergänzen |
| [GFX-018](#task-gfx-018) | Rendering 3D | FBX-Import über klar begrenzten, lizenzierten Importpfad ergänzen |
| [GFX-042](#task-gfx-042) | Partikel und VFX | Begrenzte Partikelkollisionen und ereignisbasierte Subemitter einführen |
| [GFX-059](#task-gfx-059) | Beleuchtung 3D | Indirektes Licht (Licht-Bounce) in einem begrenzten Verfahren ergänzen |
| [NET-012](#task-net-012) | Networking | NAT-Punchthrough mit definiertem Fallback prüfen und integrieren |
| [QAL-015](#task-qal-015) | Plattformen | Android-ABI-Grenzen explizit machen und zusätzliche Architektur gezielt ausbauen |
| [QAL-020](#task-qal-020) | Plattformen | Web-Jobausführung transparent machen und optionalen Threadmodus entwickeln |
| [QAL-022](#task-qal-022) | Plattformen | Optionales Web-Trimming mit nachgewiesener Script-/Reflectionkompatibilität anbieten |
| [QAL-024](#task-qal-024) | Plattformen | Desktop-Crossexport über explizite Zielbuilder statt stiller Hostannahmen ermöglichen |
| [WLD-005](#task-wld-005) | Große Welten | Floating Origin konsistent über alle benötigten Subsysteme umsetzen |

## Arbeitsregeln

1. Bearbeite die konkret ausgewählten IDs. Lies vorhandene Projektanweisungen und Konventionen; erhalte laufende Nutzeränderungen.
2. Prüfe zunächst Iststand, Beleg und Voraussetzungen. Markiere bereits gelöste Punkte mit Fundstelle und Prüfergebnis, statt sie erneut umzubauen.
3. Benenne bei fehlenden Geräten, Compilern oder Zugangsdaten den exakten Blocker. Ein Mock, ein übersprungener Test oder eine vorhandene Builderklasse zählt nicht als bestandener echter Plattformlauf.
4. Setze bestehende Schnittstellen weiter ein. Änderungen an Komponenten/Feldern müssen bei Bedarf C++, C#, Layout/ABI, Serialisierung, Inspector, Export, Tests und Dokumentation konsistent berücksichtigen.
5. Halte Fehlerbehebung und umfangreiches Refactoring getrennt. Entferne keine Integritätsprüfungen, ABI-Gates oder Rollback-Ablehnungen lediglich, damit der schnelle Pfad funktioniert.
6. Validiere das tatsächlich verbleibende Risiko mit vorhandenen und gezielt ergänzten Tests. Für eine reine Text-/Linkkorrektur reichen passende Inhalts-/Linkprüfungen; dafür keine neue Testsuite erfinden.
7. Belege Codeänderung und Ausführung getrennt. Schreibe nicht „funktioniert auf iOS“, wenn nur Code kompiliert oder ein Simulator gestartet wurde.
8. Passe bei behobenen Grenzen die Dokumentation an, aber entferne Einschränkungen erst nach dem entsprechenden Nachweis. Performancebehauptungen brauchen reproduzierbare Messwerte.
9. Verwende für Funke-Pakete deren Repository und bestehende Releasekonventionen. Geänderter Quellcode auf main ist nicht automatisch in einem bereits veröffentlichten ZIP enthalten.
10. Führe externe Veröffentlichung nur aus, wenn sie zum aktuellen Auftrag gehört. Bereits erteilte Autorisierung bleibt gültig. QAL-011 ist Vorbereitung, QAL-031 ist die tatsächliche Veröffentlichung; die Erstellung dieser Datei führt beide nicht aus.
11. Bei umfangreichen Tasks nach sinnvollen nummerierten Schritten einen überprüfbaren Zwischenstand erzeugen. Eine teilweise implementierte Funktion bleibt „teilweise erledigt“, bis alle maßgeblichen Abnahmekriterien erfüllt sind.
12. Berichte nach jedem Task: geänderte Dateien, gelöste Ursache/Verhaltensänderung, ausgeführte Prüfungen, nicht ausgeführte Prüfungen mit Grund und verbleibende Risiken. Einen zielgerichteten abgeschlossenen Task nicht endlos mit optionalen Tests ausweiten.

Abgeschlossene Aufgaben erst nach Prüfung ihrer dauerhaften Dokumentation entfernen. Bei Teilfortschritt die Restarbeit neu einstufen. [Vertragsprüfungen](Documentation/Editor/Verified-Contracts-2026-11.md) · [CI-Nachweis für 67e570bf](Documentation/Editor/Testing.md#verified-desktop-ci-run).

## Restpunkte erledigter Aufgaben

Diese Punkte blieben bei der Abnahme offen und sind keine eigenen Aufgaben.

- **EDT-058:** Ein Editor, der beim Engine-Rebuild schon läuft, lädt neu gebaute Paket-DLLs erst nach einem Neustart.
- **GFX-009:** Erreicht jedes 2D-Licht jeden Occluder, braucht das Pixel 9a für 32 × 64 `dense` rund 360 ms und für 8 × 64 rund 90 ms pro Frame. Das braucht eine andere Maßnahme, etwa Beleuchtung in reduzierter Auflösung. iOS und Web sind ungeprüft.
- **GFX-055:** Nicht gemessen ist, dass eine Szene ohne solches Material keine zusätzliche Kopie und keine Mehrkosten zeigt.
- **GFX-066:** Die Kosten von `hdrSceneColor` auf Android sind nicht gemessen.

## Aufträge mit Komplexität K2

<a id="task-edt-030"></a>

### EDT-030 – Font-Fallbacks auf weiteren Zielplattformen im Editor und Export prüfen

**Komplexität:** K2 · **Status:** implementiert; Restabnahme offen · **Priorität:** P2

**Lokaler Prüfstand (26.11.2026):** D3D12 und Vulkan zeigten auf der Radeon RX 7800 XT gemischte Schrift, Zeilenumbruch und Ersatz für U+10FFFF. Der lokale Windows-Development-Export erhielt die Glyphen. Font-Auswahl und Umordnen im Settings-Fenster, gespeicherte GUID-Reihenfolge, Caret-Eingabe neben einem CJK-Zeichen, fehlende GUID sowie Austausch und Wiederherstellung einer Fontdatei im laufenden Editor wurden geprüft. Der Filter findet die Fallback-Sektion jetzt auch per Suche.

**Verbleibende Abnahme:**

- [ ] Linux-Editor und Development-Export mit Software-Vulkan sowie die Exporte auf dem Pixel 9a und im WebGPU-Browser sind für Mischtext, Umbruch und Ersatzzeichen belegt. Auf Linux wurden auch Caret-Eingabe und Font-Hot-Reload geprüft. Auswahl und Umordnen im Linux-Editor sind ebenfalls belegt. macOS und iOS mit passendem SDK und Backend prüfen. Das ältere beta.1-SDK 67e570bf verpackte die Assets, zeigte im Windows-Export aber Ersatzzeichen. [Prüfstand und Fontvertrag](Documentation/Assets/Font-Fallbacks.md).


<a id="task-edt-045"></a>

### EDT-045 – iOS-Exporte ohne C# vom Mono-Runtime befreien

**Komplexität:** K2 · **Status:** teilweise erledigt; Restarbeit offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** bestätigt

**Voraussetzungen:** Mac mit Xcode und ein iPhone; ohne beides bleibt die Aufgabe offen.

**Erledigt (9.12.2026):** Projekte wählen ihre Script-Sprachen über die Module `Funke.Scripting.CSharp` und `Funke.Scripting.Bolt` (Projektformat 3, ältere Projekte behalten beide). Ohne C# startet weder im Editor noch in Runtime und Export eine .NET-Runtime; Desktop-Exporte enthalten kein ScriptCore, kein .NET-Bundle und unter Windows kein `nethost.dll`, Android-Exporte linken kein Mono. Verbliebene Scripts und Pakete mit C#-Schicht werden gemeldet. Messwerte und Verhalten stehen unter [Script languages](Documentation/Engine-Core/Engine-Modules.md#script-languages). Geprüft auf Windows (Runtime, Editor-Play-Mode, Development- und Release-Export) und auf einem Pixel 9a (leeres Projekt und Bolt-only-Fixture).

**Verbleibende Arbeit und Abnahme:**

- [x] `platforms/Funke.Platform.iOS`: Mono wie beim Android-Paket nur einbinden, wenn die Build-Anfrage `csharp` in `scripting` nennt (`BuildRequest.uses_scripting`), also `FUNKE_MONO_PACKAGE` optional machen, `iOSMain.mm` ohne `FunkeScriptRuntimeMono_Register` übersetzen und weder Framework-Assemblies noch Mono-Archive einbinden. **Umgesetzt am 11.12.2026 auf Windows**: `build.py` holt ohne C# kein Runtime-Pack und legt keinen `Managed`-Ordner an (ein früherer C#-Stand im selben Ausgabeordner wird entfernt), `CMakeLists.txt` bindet `FunkeMono.cmake` und `funke_link_mono` nur mit gesetztem `FUNKE_MONO_PACKAGE` ein und definiert dann `FUNKE_PLAYER_MONO`, `iOSMain.mm` übersetzt die Mono-Registrierung nur damit, `copy_content.sh` kopiert `managed` nur, wenn vorhanden. Belegt nur durch `scripts/ci/test_ios_builder.py` (7 Tests, darunter ohne C# und der Wechsel von C# zu ohne C#). Der CMake-/Xcode-Teil ist **nicht** auf einem Mac übersetzt.
- [ ] Ein Projekt ohne C# und das Bolt-only-Fixture für iOS bauen, auf einem iPhone starten und App-Größe sowie Speicher mit und ohne C# in die Dokumentation eintragen. Dabei auch ein Projekt mit C# bauen, um zu bestätigen, dass dieser Weg unverändert läuft.
- [x] Den Satz „iOS exports still link Mono“ ersetzt (Engine-Modules.md, Platform-Packages.md, Changelog, Skill `funke-build-and-ship`); dort steht jetzt, dass der iOS-Weg noch nicht auf Mac und iPhone geprüft ist. Diesen Zusatz nach der Geräteprüfung durch die Messwerte ersetzen.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.iOS/Builder/build.py`
- `Funke:platforms/Funke.Platform.iOS/Native/CMakeLists.txt`
- `Funke:platforms/Funke.Platform.iOS/Native/iOSMain.mm`
- `Funke:platforms/Funke.Platform.Android/Builder/build.py`
- `Funke:scripts/platform/funke_platform_sdk/protocol.py`
- `Funke:Github-Docs/Documentation/Engine-Core/Engine-Modules.md`

<a id="task-qal-030"></a>

### QAL-030 – Unabhängigen Nutzungsbericht für die geprüften Referenzprojekte einholen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** vorgeschlagen

**Lokaler Prüfstand (26.11.2026):** Zwei versionierte Prüfartefakte (FunkeBench 1.0.0 und der lokale Rust-&-Steel-Stand) wurden mit Hashes und [Anleitung für unabhängige Tester](Documentation/Editor/Testing.md#reference-project-acceptance-on-windows) festgehalten. Beide liefen im Editor und im Windows-Export. Im Export wurden 10.000 Entitäten bzw. New factory bis zur Freeplay-HUD geprüft. Der zweite Teststand ist lokal; die Übergabe an einen unabhängigen Tester und dessen eigener Bericht stehen aus.

**Verbleibende Abnahme:**

- [ ] Den zweiten Prüfstand zusammen mit der dokumentierten Prüfsumme bereitstellen, sobald eine Übergabe beauftragt ist.
- [ ] Einen unabhängigen Lauf mit Start, Play, Export, Aufwand und auftretenden Fehlern dokumentieren. Eigene Läufe und unabhängige Beobachtungen getrennt ausweisen.


<a id="task-qal-031"></a>

### QAL-031 – Vorbereitete Desktop-Beta veröffentlichen und den echten Downloadweg prüfen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Ausbau · **Belegstatus:** vorgeschlagen

**Stand (7.12.2026):** Der Entwurf ist nach QAL-011 abgeglichen. Der Projektinhaber hat die Veröffentlichung zurückgestellt: Die Installer stammen von `67e570bf` (15.11.) und liegen vor 63 Commits, darunter Sicherheitsfixes und die Härtung von glTF-Buffer-URIs. Die Ausnahme für unsignierte Installer gilt nur für beta.1. Für einen späteren Tag braucht es deshalb Signierung oder eine erneute Freigabe.

**Abhängigkeiten:** QAL-011 (erledigt; [Symbolablage](Documentation/Editor/Release-Operations.md#final-acceptance-and-symbol-retention))

**Voraussetzungen:** Vorbereiteter Release aus QAL-011 und saubere Installation für die öffentliche Downloadprüfung.

**Ausgangslage:** Die erste Beta liegt als Vorbereitungsentwurf vor. Der öffentliche Download und die Installation aus dem finalen Release stehen aus. [Releaseablauf](Documentation/Editor/Release-Operations.md).

**Dateien und Einstiegspunkte:**

- `Funke:.github/workflows/ci.yml`
- `Funke:README.md`
- `Funke:CHANGELOG.md`
- `Funke:Github-Docs/Documentation/Getting-Started.md`

**Anweisungen:**

1. Führe diesen Task aus, wenn die Veröffentlichung Bestandteil des aktuellen Nutzerauftrags ist; verwende ausschließlich das bestandene Releasepaket aus QAL-011.
2. Erzeuge den vorgesehenen Tag/Release nach dem bestehenden Repositoryworkflow und ordne alle Assets exakt dem geprüften Commit zu.
3. Prüfe nach dem Upload Dateinamen, Plattform-/Architekturzuordnung, Prüfsummen und den Zugriff über die tatsächlichen öffentlichen Downloadlinks.
4. Teste den dokumentierten Einstieg aus diesen Downloads und korrigiere Release Notes/README bei einem abweichenden Ziel oder fehlenden Artefakt.
5. Dokumentiere veröffentlichte Version, Commit, Assets und die tatsächlich bestandenen Nachprüfungen; ein fehlgeschlagener Upload wird nicht als Veröffentlichung ausgegeben.

**Abnahme:**

- [ ] Der in der README genannte Downloadweg liefert die passende getestete Version.
- [ ] Veröffentlichte Asset-Hashes entsprechen dem vorbereiteten Releasepaket.
- [ ] Ein veröffentlichter Stand wird nicht nachträglich stillschweigend durch andere Binaries ersetzt.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/releases) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/.github/workflows/ci.yml) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/README.md)

## Aufträge mit Komplexität K3

<a id="task-edt-010"></a>

### EDT-010 – Nativen SDK-, Inspector- und Exportablauf auf sauberer Installation abnehmen

**Komplexität:** K3 · **Status:** teilweise erledigt; Restabnahme offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 14.12.2026:** [Windows-SDK mit Umlaut im Pfad](Documentation/Scripting/Native-Scripting-Verification.md#relocated-windows-native-sdk-on-14-december-2026) geprüft. Der Installer übernimmt den benötigten CMake-Katalog. Beide PCH-Modi, DLL-Reload, Compilerfehler mit Wiederaufnahme und Header-Matrix bestanden. Offen bleiben die Abnahme auf sauberen Systemen und der macOS-Inspector samt PCH-Wechsel.

**Voraussetzungen:** Passende Desktop-SDKs, Compiler und Editor-Binaries.

**Lokaler macOS-Prüfstand (10.12.2026):** `native_scripting_test.py` bestand mit dem lokal gebauten Release-SDK und „Unix Makefiles" (macOS 27.2.1, Apple M5 Pro (arm64), Apple Clang 21.0.0 der Command Line Tools, CMake 4.4.4, .NET SDK 10.0.402, Deployment-Target 15.0, GNU Make 4 aus Homebrew). Nachtrag vom selben Tag ([macOS-Prüfbericht](Documentation/Editor/macOS-Verification-2026-12.md)): `native_abi_boundary_test.py` bestand; ein natives Probe-Script lief im Editor (Start, Space, Hot-Reload V1 → V2), der in der Szene gespeicherte Feldwert -23 überstand den Editor-Neustart, und der verschobene Development-Export mit gebündelter .NET-Laufzeit lief ohne ABI-Warnung mit Exitcode 0. Offen bleibt auf macOS nur die Feldänderung im sichtbaren Inspector mit anschließendem Speichern (die Editor Bridge ändert keine Entities mit nativen Scripts) sowie PCH an/aus im Editor.

**Ausgangslage:** Windows-/Linux-Prüfungen und ihre SDK-Stände sind [dokumentiert](Documentation/Scripting/Native-Scripting-Verification.md). Auf macOS die erweiterte Header-Matrix, PCH an/aus, Compilerfehler und Wiederherstellung abnehmen. Im Editor ein registriertes Feld ändern, speichern und erneut öffnen. Den nativen Development-Export verschieben und mit gebündelter .NET-Laufzeit auf Feldwert, Eingabe, Destroy, Exitcode und ABI-Diagnosen prüfen. [CI-Nachweis für 67e570bf](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Editor/src/Gui/AssetBrowserActions.cpp`
- `Funke:Funke-Engine/src/Scripting/ScriptSystem.cpp`
- `Funke:Funke-Engine/src/Scripting/NativeScriptHost.cpp`
- `Funke:Tests/Funke-Engine-Tests/src/EditorScriptPlatformTests.cpp`

**Anweisungen:**

1. Nutze die vorhandenen Installer/SDKs und erstelle pro Desktopplattform ein minimales natives Skript ausschließlich über den vorgesehenen Editorworkflow.
2. Prüfe Compilerentdeckung, CMake-Generator, Quellverzeichnis, Inspectorfelder, erste Kompilierung und inkrementellen Reload.
3. Prüfe einen absichtlichen Compilerfehler, anschließend Korrektur und Wiederaufnahme, ohne Projektdateien von Hand zu reparieren.
4. Ordne jeden Fehler konkret Toolchain, SDK-Bundle oder Engine zu und ergänze nur dafür einen passenden Gate-/Regressionstest.
5. Verwende die Installations-/Relocation-Infrastruktur aus QAL-009 mit; dieser Task besitzt die Native-Script-Details, QAL-009 den vollständigen Installationsablauf.

**Abnahme:**

- [ ] Für jede geprüfte Plattform liegen Toolchainversionen, Befehle und Ergebnisartefakte vor.
- [ ] Die korrigierte Skriptänderung erreicht Editor und exportiertes Spiel; verbleibende Plattformblocker sind explizit benannt.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Editor/src/Gui/AssetBrowserActions.cpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Scripting/ScriptSystem.cpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Scripting/NativeScriptHost.cpp) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Tests/Funke-Engine-Tests/src/EditorScriptPlatformTests.cpp)

<a id="task-edt-041"></a>

### EDT-041 – Drag-and-drop von Assets zu externen Anwendungen auf Linux und macOS ergänzen

**Komplexität:** K3 · **Status:** teilweise erledigt; Restarbeit offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Voraussetzungen:** Echte Desktopumgebungen/Dateimanager unter Linux und macOS erforderlich; Wayland/X11 unterscheiden und separat protokollieren.

**Ausgangslage:** Laut Known Limitations funktioniert das Ziehen aus dem Asset Browser zu anderen Anwendungen nur auf Windows.

**Stand (10.12.2026):** macOS ist umgesetzt (`Funke-EditorCore/src/Gui/MacFileDrag.mm`, AppKit-Dragging-Session mit Datei-URLs, nur Kopieren, kein Drop zurück in den Editor). Der Editor baut und startet damit auf macOS 27.2.1 arm64; die Editor-Tests bestehen. Der Projektinhaber hat am selben Tag von Hand eine Datei aus dem Asset Browser gezogen; sie kam beim Empfänger an. Known Limitations nennt macOS deshalb nicht mehr als Grenze. Nicht einzeln protokolliert sind eine zweite Anwendung, Umlaute und Leerzeichen, mehrere Dateien und ein abgebrochener Drag (der Agentenlauf durfte keine Mauseingabe senden). Linux ist nicht begonnen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Editor/src/Gui/AssetBrowserActions.cpp`
- `Funke:Funke-Engine/src/Core/Platform.hpp`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`

**Anweisungen:**

1. Verfolge den bestehenden Windows-Dragout-Pfad und definiere im Plattformlayer ein gemeinsames Dateiliste-/URI-Vertragsformat.
2. Implementiere den passenden nativen beziehungsweise SDL-gestützten Dragout-Pfad für die tatsächlich unterstützten Desktopumgebungen.
3. Behandle Unicode, Leerzeichen, mehrere Dateien, abgebrochenen Drag und nicht mehr vorhandene Dateien.
4. Erhalte internes Entity-/Asset-Drag-and-drop und verhindere versehentliches Verschieben der Projektquellen.
5. Prüfe Übergabe an Finder beziehungsweise einen passenden Linux-Dateimanager und eine zweite externe Anwendung.

**Abnahme:**

- [ ] Externe Empfänger erhalten gültige Dateiverweise ohne kaputte Kodierung.
- [ ] Abbruch verändert keine Assets.
- [ ] Nicht unterstützte Desktopvarianten werden korrekt ausgewiesen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Editor/src/Gui/AssetBrowserActions.cpp)

<a id="task-edt-046"></a>

### EDT-046 – ScriptEngine in C#-Host und sprachneutrale Fassade trennen

**Komplexität:** K3 · **Status:** teilweise erledigt; Restarbeit offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** bestätigt

**Erledigt (9.12.2026):** `ScriptSystem.cpp` plant nur noch und erreicht C#, Bolt und Native Scripts ausschließlich über `ScriptLanguageHost`/`ScriptHosts`; der C#- und der Native-Host stehen in `ScriptBuiltInHosts.cpp`, `ScriptHostRegistration.cpp` ist die einzige Kerndatei, die Hosts nennt. Der Rückfall für die gespeicherte Sprache liegt in `ScriptPreferences`. Compile-Schalter `FUNKE_WITH_CSHARP` und `FUNKE_WITH_BOLT` (Premake `--without-csharp`/`--without-bolt`, CMake `SCRIPTING`, Plattform-Exporte) bauen in allen vier Kombinationen. Der Umbau ist mit drei Prüfprojekten gegen die Runtime vor dem Umbau verglichen: Callback-Protokolle für C#-Lebenszyklus (81 Zeilen), Kollisionen (19) und Native Scripts (10) sind identisch; C#-Hot-Reload und Native-Build liefen im Editor. Einzelheiten und Messwerte: [Script language hosts](Documentation/Engine-Core/Engine-Modules.md#script-language-hosts).

**Ausgangslage:** `ScriptEngine` ist weiterhin zugleich C#-Callback-Tabelle und Fassade für Szenen- und Global-Systeme, Data Assets und Editorfenster aller Sprachen (rund 420 Aufrufe außerhalb des Scripting-Ordners). Der Zustand der beiden eingebauten Hosts liegt in statischen Membern von `ScriptSystem`. Ohne C#-Host bleibt dieser Code übersetzt und spart deshalb nur etwa 10 KB.

**Verbleibende Arbeit und Abnahme:**

- [ ] `ScriptEngine` in den C#-Host und eine sprachneutrale Fassade teilen, sodass `FUNKE_WITH_CSHARP=0` den C#-Teil tatsächlich weglässt; `ScriptBuiltInHosts.cpp` in je eine Datei für C# und Native trennen und den Zustand aus `ScriptSystem` in die Hosts verlegen.
- [ ] Vorher und nachher mit `bin-int/_agent/ScriptModules/lifecycle.ps1` (Projekte Lifecycle, Collide, NativeLife) vergleichen und die Prüfprojekte als Fixtures unter `Tests/Fixtures` aufnehmen.
- [ ] Hot Reload bei laufendem Play-Modus für C#, Native und Bolt prüfen; die Editor-Bridge beendet den Play-Modus beim Recompile und deckt das nicht ab.
- [ ] Die vier Kombinationen in eine CI-Matrix aufnehmen (analog `scripts/ci/physics_module_matrix.py`) und dort eine gültige Teilmenge der Engine-Suite ausführen.
- [ ] Größe eines Web- und eines iOS-Builds ohne Hosts messen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Scripting/ScriptLanguageHost.hpp`
- `Funke:Funke-Engine/src/Scripting/ScriptBuiltInHosts.cpp`
- `Funke:Funke-Engine/src/Scripting/ScriptSystem.cpp`
- `Funke:Funke-Engine/src/Scripting/ScriptEngine.cpp`
- `Funke:Funke-Engine/EngineModules.json`
- `Funke:scripts/ci/physics_module_matrix.py`
- `Funke:Tests/Funke-Engine-Tests/src/ScriptLanguageHostTests.cpp`

<a id="task-edt-047"></a>

### EDT-047 – C#- und Bolt-Host als versionsgebundene Engine-Pakete ausliefern

**Komplexität:** K3 · **Status:** offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** bestätigt

**Abhängigkeiten:** EDT-046 (Hosts hinter der Schnittstelle; `ScriptEngine` noch nicht geteilt)

**Ausgangslage:** Beide Hosts werden mit der Engine gebaut und ausgeliefert. Das Bolt-SDK und das .NET SDK sind bereits getrennte Installationen, das Mono-Plattformpaket liefert die C#-Runtime für Android, iOS und Web. Die C#-Interop-Tabelle ändert sich mit fast jeder Engine-Funktion (Layout-Version 67 am 9.12.2026), und die Bindings greifen auf nicht exportierte Engine-Interna zu. Ein eigenständig versioniertes Registry-Paket würde deshalb für jede solche Änderung zwei abgestimmte Releases verlangen.

**Dateien und Einstiegspunkte:**

- `Funke:packages`
- `Funke:Funke-Engine/src/Scripting`
- `Funke:Funke-ScriptCore`
- `Funke:Funke-BoltScriptCore`
- `Funke:Funke-ScriptCompiler`
- `Funke:installer`
- `Funke:platforms/Funke.ScriptRuntime.Mono`

**Anweisungen:**

1. Verschiebe C#- und Bolt-Host samt Bindings in zwei Engine-Pakete unter `packages/`, die an die Engine-Version gebunden sind und mit ihr gebaut werden. Auf Android, iOS und Web linken ihre nativen Schichten statisch.
2. Biete beide Pakete im Installer und Launcher als optionale Komponenten an. Fehlt die Komponente einer im Projekt aktiven Sprache, nennt der Editor sie und bietet die Installation an.
3. Lehne ein Paket ab, dessen Engine-Version oder Interop-Layout nicht zur Engine passt.
4. Bewerte eine Veröffentlichung in der Paket-Registry erst, wenn die Bindingtabelle aus einer einzigen Beschreibung erzeugt wird und die Host-Schnittstelle über mehrere Releases stabil war. Halte das Ergebnis fest.

**Abnahme:**

- [ ] Eine Installation ohne C#-Komponente öffnet und exportiert ein Bolt-only-Projekt.
- [ ] Eine Installation ohne Bolt-Komponente öffnet und exportiert ein C#-Projekt.
- [ ] Ein Projekt, dessen Sprache nicht installiert ist, erhält eine Meldung mit Installationsweg.
- [ ] Ein Paket mit abweichender Engine-Version oder abweichendem Interop-Layout wird vor dem Laden abgelehnt.

<a id="task-gfx-013"></a>

### GFX-013 – Lichtmasken und selbstleuchtende Ausschlüsse für 2D einführen

**Komplexität:** K3 · **Status:** implementiert unter Windows; Mobil/Web und Release offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Stand 14.12.2026:** 16 Lichtlayer (`Light2D.Layers`) und die neue Paketkomponente `LightReceiver2D` (Layer, Emission 0–1) für Sprites, Tilemaps, Terrain, Welttext, Partikel und 2D-Meshes. Die Engine trägt je Instanz einen 24-Bit-Surface-Tag und schreibt nur auf Anforderung eines Szeneneffekts (`WantsSurface`) zwei zusätzliche Ziele (Emission, Lichtgruppen); ohne abweichende Receiver entstehen keine Kosten. Der Lichtpass rechnet `(Farbe − Emission)·Beleuchtung + Emission`. Ambient und Occluder ignorieren Layer. Alte Szenen rendern pixelgleich (Vergleich alter/neuer Paketstand). Belege: Engine 1192, Editor 339, Paket-Harness 11/11, Showcase-Lauf mit Screenshotprüfung (überlappende Receiver, halbtransparentes Glas, gleiche Ergebnisse bei umgekehrter Zeichenreihenfolge, UI unverändert). Paket im Registry-Klon, uncommittet; `Funke.Tilemap2D` braucht jetzt die neue Engine-API, Versionssprung offen. Offen: Android/iOS/Web, GPU-Kosten der Zusatzziele, Welt-UI-Canvases schreiben keine Surface-Ziele.

**Abhängigkeiten:** GFX-012 (erledigt)

**Ausgangslage:** Die Beleuchtung wirkt auf das kombinierte Weltbild. Per-Layer-Masks und Emissive-Ausschlüsse fehlen ausdrücklich; aus der fertigen Farbe lassen sie sich nicht zuverlässig rekonstruieren.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Lighting2D/src/LightingShader.hpp`
- `Funke-PackageRegistry:packages/Funke.Lighting2D/include/Lighting2DComponents.hpp`
- `Funke:Funke-Engine/src/Graphics/Renderer2D.cpp`

**Anweisungen:**

1. Definiere Light-Layer, Receiver-Masken und einen Emissive-/Unlit-Vertrag für Sprites, Terrain, Text und Partikel.
2. Transportiere die nötigen Masken bzw. getrennten Beiträge durch den Renderer bis zum Lichtpass.
3. Ergänze Inspector, Serialisierung und C#/C++-Schnittstellen.
4. Prüfe sich überlappende Empfänger mit verschiedenen Masken, UI und halbtransparente Materialien.
5. Dokumentiere die Interaktion mit zusätzlichen Szenen und optionalen Normalmaps.

**Abnahme:**

- [ ] Ein Licht beeinflusst ausschließlich die vorgesehenen Empfänger.
- [ ] Emissive-/Unlit-Inhalte bleiben trotz dunklem Ambient sichtbar.
- [ ] Keine Änderung allein aufgrund der Renderreihenfolge gleichartiger transparenter Empfänger.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/src/LightingShader.hpp)

<a id="task-inp-007"></a>

### INP-007 – Stabile Controllerzuordnung und Join-on-Press ergänzen

**Komplexität:** K3 · **Status:** implementiert; Praxistest mit physischen Controllern offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Stand 14.12.2026:** Engine: `Input` führt je Slot Instanz-ID, Name, GUID, Seriennummer, Pfad und Vendor/Product; C# `Input.GetGamepadDevice`, `GamepadConnected`/`GamepadDisconnected` (Interop-Layout 77). Stabil sind nur die Instanz-ID innerhalb eines Laufs und die Seriennummer, sofern ein Treiber sie meldet; die GUID benennt nur das Modell. `--input-script` und Editor Bridge steuern bis zu vier gleiche virtuelle Controller (`"index"`). Funke.Input (Registry-Klon `C:\Users\benso\source\repos\Funke-PackageRegistry`, uncommittet): `PlayerInputManager`/`InputPlayer` mit Join-on-Press, Leave, Abziehen ohne hängende Actions (Abbruch statt Release), Wiederanstecken zum selben Spieler (Seriennummer, sonst nur bei eindeutigem Modell; bei mehreren Kandidaten entscheidet das Spiel), an Instanz-IDs gepinnte Maps, Einzelspieler-Gerätewechsel und Rebinding-Profile je Spieler. Belege: 333/333 Pakettests (16 neu; `dotnet test tests/Funke.Input.Tests -p:FunkeEngineRoot=<Engine-Checkout>`), Engine-Filter 51/51, Runtime-Lauf mit echtem SDL-Hotplug virtueller Controller. Offen: physische Controller, zwei gleiche echte Pads, von echten Treibern gemeldete Seriennummern.

**Voraussetzungen:** Reale Controller für Hotplug und Mehrspielerzuordnung.

**Ausgangslage:** Das Paket verwendet Slots 0–3; stabile Geräteidentitäten und Join-on-Press fehlen laut README.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Core/Input.cpp`
- `Funke:Funke-Engine/src/Core/Input.hpp`
- `Funke-PackageRegistry:packages/Funke.Input/Source/InputActionMap.cs`

**Anweisungen:**

1. Prüfe, welche SDL-Gerätekennungen pro Lauf beziehungsweise über Neustarts tatsächlich stabil sind; behaupte keine dauerhafte Identität allein anhand gleicher Modellnamen.
2. Ergänze eine Player-/Device-Zuordnung oberhalb der vorhandenen Slots und definierte Join/Leave-Ereignisse.
3. Behandle Abziehen, Wiederanstecken, zwei gleiche Controller und Wechsel des primären Eingabegeräts.
4. Binde Rebindingprofile an Spieler/Profile; vermische keine Bindings verschiedener lokaler Spieler.
5. Prüfe den Ablauf mit echten Geräten und simulierbaren Hotplug-Ereignissen.

**Abnahme:**

- [ ] Ein Controllerwechsel verschiebt nicht unbemerkt die Steuerung zwischen Spielern.
- [ ] Hotplug hinterlässt keine dauerhaft gedrückten Actions.
- [ ] Fehlende physische Geräte werden als ausstehender Praxistest dokumentiert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Input/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Input/Source/InputActionMap.cs)

<a id="task-inp-009"></a>

### INP-009 – Visuellen Action-Map-Editor mit Rebindingvorschau bauen

**Komplexität:** K3 · **Status:** teilweise erledigt; Restarbeit offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Stand 13.12.2026:** Das Input-Actions-Fenster von Funke.Input hat Anzeigenamen, Chords, eine Problemansicht, eine Bestätigung bei Typwechseln und eine Testansicht mit Capture; per Editor Bridge und Unit-Tests geprüft. Funke.Input 0.2.0 ist nicht veröffentlicht. [Verträge](Documentation/Packages/Input-Networking-Contracts.md)

- [ ] Manuelle Bedienprüfung im Input-Actions-Fenster mit echter Maus/Tastatur und physischem Controller: Klickbedienung, Live-Werte in der Testansicht, Capture inklusive Apply sowie Bestätigung, dass das laufende Spiel währenddessen keine Eingaben erhält.

**Abhängigkeiten:** INP-002 (erledigt; siehe Vertragsdokumentation), INP-008 (erledigt; siehe Vertragsdokumentation)

**Voraussetzungen:** Editorbuild und tatsächliche Bedienprüfung zusätzlich; neue Fenster nicht nur per Unit-Test als fertig erklären.

**Ausgangslage:** Die fehlende visuelle Bearbeitung ist ausdrücklich dokumentiert; bestehende Eingabe- und Rebinding-APIs sollen wiederverwendet werden.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Input/ (Editor-Erweiterung neu)`
- `Funke:Github-Docs/Documentation/Packages/Writing-Packages.md`

**Anweisungen:**

1. Erstelle ein Paket-Editorfenster für Maps, Actions, Bindinglisten, Composites, Deadzones und Anzeigenamen auf Basis der serialisierbaren Definitionen.
2. Integriere Undo/Redo, Dirty-Markierung, Validierungsfehler und Speichern über vorhandene Editorservices.
3. Zeige Konflikte an und biete eine kontrollierte Test-/Capturefunktion; Eingaben im Editor dürfen nicht ungewollt das Spiel steuern.
4. Prüfe Tastatur, Maus, Controller und ein geladenes Profil an einem kleinen Beispielprojekt.

**Abnahme:**

- [ ] Eine vollständige WASD-/Controller-Map lässt sich ohne Quellcodeänderung erstellen und nutzen.
- [ ] Undo/Redo und Reload erhalten IDs und Defaults.
- [ ] Fehlende Controls beziehungsweise ungültige Typwechsel werden angezeigt.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Input/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Packages/Writing-Packages.md)

<a id="task-mem-003"></a>

### MEM-003 – Speicherdiagnostik auf Linux und macOS als verifizierten Weg anbieten

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** MEM-001 (erledigt; siehe Vertragsdokumentation)

**Voraussetzungen:** Native Builds und Sanitizer-Läufe je Betriebssystem zusätzlich; ohne verfügbares Betriebssystem bleibt dessen Nachweis offen.

**Ausgangslage:** Der geprüfte Memory-Header bietet den globalen Tracking-Pfad nur für Windows-Debug. Das ist kein Nachweis eines Leaks auf anderen Plattformen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Core/Memory.hpp`
- `Funke:Funke-Engine/src/Core/Memory.cpp`
- `Funke:Funke-Engine/src/Profiling/Profiler.hpp`

**Anweisungen:**

1. Definiere, welche Messwerte überall benötigt werden: native CPU-Allokationen, Arenas, GPU-Speicher und verwalteter Heap sind getrennte Kategorien.
2. Prüfe vorhandene Tracy-/Sanitizer-Integrationen und ergänze eine portable Diagnoseanbindung mit eindeutigen Capability-Angaben; überschreibe nicht unüberlegt jeden globalen Allocator.
3. Berücksichtige aligned/sized new/delete, Rekursion des Trackers und Modul-/DLL-Grenzen, falls ein globaler Hook tatsächlich benötigt wird.
4. Markiere nicht messbare Bereiche als unbekannt statt mit scheinbar vollständigen Nullwerten.
5. Vergleiche einen reproduzierbaren Allocate/Free-/Szenenwechsel-Fall auf Windows, Linux und macOS und dokumentiere Kosten und Grenzen.

**Abnahme:**

- [ ] Alle Desktopplattformen haben einen beschriebenen und ausprobierten Diagnoseweg.
- [ ] Statistiken behaupten keine vollständige Sicht auf uninstrumentierte Speicherbereiche.
- [ ] Tracking verursacht keine ABI-Konflikte und bleibt für normale Release-Builds abschaltbar.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Core/Memory.hpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Core/Memory.cpp)

Windows Debug mit globaler Allocation-Interception und den neuen Lifecycle-Fällen gesondert abgleichen. [Speicher-Prüfstand](Documentation/Editor/Memory-Lifecycle-Verification.md).

<a id="task-net-011"></a>

### NET-011 – Relay-Anbindung als austauschbaren Verbindungsweg vorbereiten

**Komplexität:** K3 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** NET-004 (erledigt; siehe Vertragsdokumentation), NET-010 (erledigt, siehe [Verschlüsselte Verbindungen](Documentation/Packages/Input-Networking-Contracts.md#net-010--verschlüsselte-verbindungen))

**Voraussetzungen:** Providerzugang und Testdienst für die tatsächliche Relay-Verbindung.

**Ausgangslage:** Ein Relay ist nicht enthalten. Direkte Internetverbindungen erfordern erreichbare Ports beziehungsweise einen öffentlich erreichbaren Server.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Networking/Source/Internal/Transport.cs`
- `Funke-PackageRegistry:packages/Funke.Networking/Source/NetworkManager.cs`

**Anweisungen:**

1. Definiere eine Relay-/Session-Provider-Schnittstelle mit kurzlebigen Zugangsdaten, Limits und klaren Fehlercodes.
2. Implementiere einen lokalen Referenzadapter oder einen ausdrücklich ausgewählten verfügbaren Provider; binde die Engine nicht fest an einen kostenpflichtigen Dienst.
3. Erhalte den direkten UDP-/WebSocket-Pfad und biete eine explizite Verbindungsstrategie an.
4. Prüfe Ablauf/Erneuerung von Tokens, Serverwechsel, Relay-Ausfall und Bandbreitenlimits.
5. Dokumentiere Betriebsaufwand und trenne vorbereiteten Adapter von tatsächlicher externer Bereitstellung.

**Abnahme:**

- [ ] Ein Beispiel kann über den geprüften Relaypfad verbinden.
- [ ] Zugangsdaten sind kurzlebig und werden nicht im Projekt eingecheckt.
- [ ] Der direkte Verbindungsweg bleibt nutzbar.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Networking/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Networking/Source/Internal/Transport.cs)

<a id="task-prf-004"></a>
<a id="task-perf-16"></a>

### PERF-16 – Regressionsschwellen auf kontrollierter CPU-/GPU-Hardware kalibrieren

**Komplexität:** K3 · **Status:** Restabnahme offen · **Priorität:** P2

Hier ist die verbleibende Schwellenprüfung aus PRF-004 zusammengeführt. Der CI-Trend auf gemeinsam genutzter Hardware und die Erkennung eines künstlichen Rückschritts sind belegt. [Messvertrag](Documentation/Editor/Benchmark-Results.md) · [Prüfstand](Documentation/Editor/Performance-Remaining-2026-11.md#perf-15-and-perf-16-evidence-still-unavailable).

- [ ] Die Referenzfälle aus PRF-002 (erledigt) auf einem kontrollierten Runner wiederholen. Build, Workload, Treiber und Geräteklasse binden, Rohdaten und Streuung auswerten.
- [ ] Relative und absolute Schwellen sowie Mindeststichprobe mit einem kontrollierten Rückschritt und unveränderten Wiederholungen prüfen. Baseline- und Hardwarewechsel im CI-Artefakt mit Grund festhalten.

<a id="task-pm-24"></a>

### PM-24 – Physikmodulvarianten auf Geräten und im Release-SDK abnehmen

**Komplexität:** K3 · **Status:** teilweise erledigt (Release-SDK/Installer unter Windows, Desktop-CI, Android-Emulator); iOS offen · **Priorität:** P0

**Stand 22.12.2026:** [CI-Lauf 49819175446](https://github.com/Ben-Scr/Funke/actions/runs/49819175446) (16.12., `83f282d3`) baute neun Varianten unter Windows, baute und testete `v2-2d-3d` unter Linux und macOS und konfigurierte dort je neun CMake-Varianten. `android_smoke_lane.py` hat die Fälle `physics-on` und `physics-off`; beide liefen auf einem Android-15-Emulator (x86_64-Image, arm64-APK übersetzt), `physics-off` 4/4, `physics-on` 3/4 mit einem ungeklärten Prozessende ohne Absturzbericht. [Nachweis](Documentation/Engine-Core/Physics-Modules-Verification.md#desktop-ci-and-android-emulator-on-22-december-2026). **Blockiert:** iOS braucht einen Mac mit Xcode und ein iPhone. Ein Lauf auf einem echten Android-Gerät steht aus (keines verbunden).

**Stand 14.12.2026:** [Windows-SDK und Modulprüfungen](Documentation/Engine-Core/Physics-Modules-Verification.md#additional-sdk-and-module-checks-on-14-december-2026) auf dem Arbeitsbaum zu `bd62b08e`. ZIP und Setup bestanden den Fallback und die Ablehnung bei exakter Modulauswahl. Das Test-SDK ist wegen abweichender Build-Stempel nicht freigabefähig. Der native CMake-Katalog und die Varianten mit Sprach- und Textsuffixen sind korrigiert. Ein exakter 2D-Export ohne Physik und Scriptsprachen lief mit der deklarierten Dist-Variante. Unter WSL bestanden neun Premake- und neun CMake-Konfigurationen. Die C#-Browserfälle sind [seit dem 11.12. belegt](Documentation/Engine-Core/Physics-Modules-Verification.md#c-physics-calls-in-the-browser-on-11-december-2026).

- [x] Lokal auf macOS 27.2.1 arm64 bestanden am 10.12.2026 `physics_cmake_matrix.py` und `physics_module_matrix.py --build --variant v2-2d-3d` auf `f3490aac` mit den macOS-Buildkorrekturen dieses Tages. Linux und macOS bestanden am 16.12.2026 in CI (`83f282d3`).
- [ ] Die Linux-/macOS-CI-Artefakte für Rendering-only und Vollbuild mit dem vorgesehenen Integrationsstand abgleichen. Die entsprechenden Jobs am veröffentlichten Stand bestanden. [CI-Nachweis für 67e570bf](Documentation/Editor/Testing.md#verified-desktop-ci-run)
- [x] Android-APKs mit und ohne Physik auf Gerät oder Emulator starten. (22.12.2026, Emulator)
- [ ] Varianten mit und ohne Physik auf iOS bauen und ausführen.

[Modulverträge](Documentation/Engine-Core/Engine-Modules.md) · [Prüfbericht und Vergleichsgrenzen](Documentation/Engine-Core/Physics-Modules-Verification.md).

<a id="task-prf-005"></a>

### PRF-005 – Langzeittest für Szenen, Hot Reload und Ressourcenfreigabe einrichten

**Komplexität:** K3 · **Status:** zurückgestellt · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** prüfen

**Abhängigkeiten:** PRF-001 (erledigt; siehe Vertragsdokumentation)

**Voraussetzungen:** Reproduzierbarer, sauber beendbarer Soak-Harness mit fortlaufender Zeitreihe.

**Ausgangslage:** Der [120-Zyklen-Mischlauf](Documentation/Editor/Memory-Lifecycle-Verification.md#completed-post-fix-mixed-run-20-november-2026) ist abgenommen. Für den zurückgestellten mehrstündigen Soak fehlen eine längere Zeitreihe, Ressourcen- und Frametime-Verlauf. Vorhandenen Harness und dieselben Lebenszyklusmarker weiterverwenden.

**Dateien und Einstiegspunkte:**

- `Funke:scripts/ci/runtime_smoke_test.py`
- `Funke:scripts/ci/agent_workflow_test.py`
- `Funke:Tests/Funke-ScriptCore-Tests/ScriptAssemblyReloadTests.cs`

**Anweisungen:**

1. Automatisiere einen wiederholbaren Ablauf aus Szene laden, spielen, Ressourcen erzeugen/freigeben, Szene wechseln und optional Hot Reload.
2. Speichere nach Warmup periodisch Speicher, offene Ressourcen, Frametime und Fehlerzähler.
3. Trenne erwartete Caches mit Plateau von monotonem Wachstum; beobachte nach Freigabe mehrere Zyklen.
4. Beende den Test sauber mit Fehlerartefakten; Timeout ist kein Erfolg und Logdrosselung darf Fehlerzähler nicht verstecken.

**Abnahme:**

- [ ] Ein mehrstündiger Lauf erzeugt eine auswertbare Zeitreihe.
- [ ] Wachstum nach Warmup ist erklärt oder als Folgefehler mit Repro dokumentiert.
- [ ] Scene-/Assembly-Lebensdauern werden über mehrere Zyklen überprüft.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/scripts/ci/runtime_smoke_test.py) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Tests/Funke-ScriptCore-Tests/ScriptAssemblyReloadTests.cs)

<a id="task-qal-008"></a>

### QAL-008 – Desktop-Unterstützung mit einer reproduzierbaren Laufzeitmatrix belegen

**Komplexität:** K3 · **Status:** teilweise erledigt (Windows-Zeile); Restarbeit offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 14.12.2026:** [Matrixreport](Documentation/Editor/Desktop-Runtime-Matrix-2026-12.md) mit Pass/Fail/Unbestätigt je Feld angelegt. Windows-Zeile (Windows 11 26300, Ryzen 9 7900X, D3D12 auf RX 7800 XT, Treiber 32.0.32029.2010, gebündeltes .NET 10.0.14): ein verschobener Development-Export (Baum-SHA-256 `cc81aa29…`, Pfad mit Umlauten, fremdes cwd) bestand Assetload, Scriptupdate, Input, Audioinitialisierung, PlayerPrefs/SaveData über zwei Läufe, Exitcode 0, Minimieren/Größenänderung ohne Fokus und eine 600-s-Sitzung. Fehlerfälle (kein Grafikbackend, fehlende Assets, .NET, ScriptCore, Spielassembly) melden sich klar im Log; zwei stille Fälle behoben und in `desktop_export_smoke_test.py` abgesichert. macOS-Zeile aus dem Bericht vom 10.12. übernommen. Offen: Linux-Zeile, hörbare Ausgabe, Fokuswechsel, Sleep/Resume, echter fehlender D3D12-Treiber, Kaltstartvergleich der reduzierten Variante. [Zwei Exporte aus dem Windows-Test-ZIP](Documentation/Editor/Desktop-Runtime-Matrix-2026-12.md#repeated-windows-exports-on-14-december-2026) mit voller Runtime waren bei warmem Cache bytegleich (152 Dateien). Der verschobene Player bestand beide Läufe. Startfehler erscheinen nur im Log, ohne Dialog.

**Abhängigkeiten:** [QAL-001](Documentation/Editor/Testing.md#windows-installed-package-under-reduced-path), [QAL-002](Documentation/Editor/Testing.md#linux-editor-startup-and-recovery-acceptance), [QAL-003](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Voraussetzungen:** Windows-, Linux- und macOS-Systeme mit den jeweils geprüften GPUs und Treibern.

**Lokaler macOS-Prüfstand (10.12.2026):** Erste Zeile für Apple Silicon außerhalb der CI: macOS 27.2.1, Apple M5 Pro (arm64), Apple Clang 21.0.0 der Command Line Tools, CMake 4.4.4, .NET SDK 10.0.402, Deployment-Target 15.0, GNU Make 4 aus Homebrew, Dawn auf Metal. Bestanden: Engine-Tests (1092 Fälle), Editor-Tests (302 Fälle), Runtime-Smoke für Release und Dist mit Scripting, Development-Export mit gebündelter .NET-Laufzeit nach Verschieben in einen Pfad mit Leerzeichen und Umlaut, Editor-Bridge und Agenten-Workflow. Der erste Bridge-Lauf scheiterte einmal an „editor is still loading" beim Kaltstart und bestand in der Wiederholung. Nicht geprüft: Input, Audioausgabe, Save/Load, Sleep/Resume, Langzeitsitzung, Intel-Macs, ältere macOS-Versionen. Der Stand ist ein lokaler Arbeitsbaum auf `f3490aac`, kein versionierter Export mit Prüfsumme. Nachtrag vom selben Tag: Metal-GPU-Gate auf echter Hardware, Input, PlayerPrefs/SaveData über zwei Läufe, Audiowiedergabe-Status und der Absturzbericht sind jetzt geprüft; Details, gefundene Fehler und die verbleibenden Lücken (Intel, macOS 15/26, DMG lokal, Notarisierung, Sleep/Resume, Langzeitsitzung) stehen im [macOS-Prüfbericht](Documentation/Editor/macOS-Verification-2026-12.md).

**Ausgangslage:** Die aktuellen Desktop-Builds, Release-Tests und mehrere Laufzeit-/Exportprüfungen sind belegt; Dokumentation nennt Linux/macOS deutlich weniger getestet. Einzelne Runner ersetzen keine bekannte Hardware-/Betriebssystemmatrix.

**Dateien und Einstiegspunkte:**

- `Funke:.github/workflows/ci.yml`
- `Funke:scripts/ci/runtime_smoke_test.py`
- `Funke:scripts/ci/desktop_export_smoke_test.py`
- `Funke:Github-Docs/Documentation/Editor/Building-and-Shipping.md`

**Anweisungen:**

1. Lege eine kleine unterstützte Referenzmatrix mit OS-Version, CPU-Architektur, Grafikbackend, GPU/Treiber und .NET-Version fest.
2. Prüfe pro verfügbarer Kombination denselben versionierten Export mit Assetload, Scriptupdate, Input, Audioinitialisierung, Save-/Load und sauberem Beenden.
3. Ergänze Start ohne Grafiktreiber beziehungsweise mit fehlenden Laufzeitvoraussetzungen als klare Fehlermeldungstests.
4. Dokumentiere tatsächliche Laufzeit, Prüfsumme des Exports und beobachtete Grenzen statt allgemeiner Plattformversprechen.
5. Prüfe Langzeitsitzungen und Sleep-/Resume-/Fensterwechsel separat und ordne die Ergebnisse der getesteten Plattform zu.

**Abnahme:**

- [ ] Es gibt einen auf einen Commit/Export bezogenen Matrixreport mit eindeutigen Pass-/Fail-/Unbestätigt-Feldern.
- [ ] Behauptete Baselinekombinationen wurden tatsächlich ausgeführt.
- [ ] Neue Aussagen zu zusätzlichen Distributionen/Intel-Macs/Grafiktreibern werden nur bei vorliegendem Nachweis ergänzt.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/.github/workflows/ci.yml) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Building-and-Shipping.md)

<a id="task-qal-009"></a>

### QAL-009 – Installierte Editor-/SDK-/Playerabläufe ohne Source-Checkout prüfen

**Komplexität:** K3 · **Status:** teilweise erledigt; Restabnahme offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** bestätigt

**Stand 14.12.2026:** [Windows-Test-ZIP unter reduziertem PATH](Documentation/Editor/Standalone-Verification.md#windows-host-check-on-14-december-2026) bestanden, einschließlich Launcher, lokalem Paket, zwei Scriptrevisionen und beiden verschobenen Playern. Der Harness vergleicht die Export-Hashes vor und nach dem Kopieren. Das Testsystem enthielt weiterhin eine Toolchain. Installation, Upgrade und Deinstallation auf einem sauberen Zielsystem stehen aus.

**Abhängigkeiten:** [QAL-001](Documentation/Editor/Testing.md#windows-installed-package-under-reduced-path), [QAL-002](Documentation/Editor/Testing.md#linux-editor-startup-and-recovery-acceptance), [QAL-003](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Voraussetzungen:** Saubere virtuelle oder physische Zielsysteme.

**Ausgangslage:** Der installierte Windows-Workflow hat auf dem Hosted Runner mit reduziertem PATH beide Scriptrevisionen und beide verschobenen Player bestanden. Die Abnahme auf sauberen Zielsystemen ohne Checkout oder native Toolchain bleibt offen. [CI-Nachweis für 67e570bf](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Dateien und Einstiegspunkte:**

- `Funke:scripts/ci/standalone_sdk_test.py`
- `Funke:scripts/ci/test_standalone_sdk.py`
- `Funke:Github-Docs/Documentation/Editor/Standalone-Verification.md`
- `Funke:installer/linux/smoke_test.py`
- `Funke:installer/macos/smoke_test.py`
- `Funke:scripts/ci/installer_smoke_test.ps1`

**Anweisungen:**

1. Erzeuge eine disposable Testumgebung ohne Engine-Checkout, lokale Buildartefakte und Paketcache; installiere ausschließlich deklarierte Voraussetzungen und das zu prüfende Bundle.
2. Führe Projektanlage, C#-Bearbeitung/Recompile, lokales Paket, Editor-Play und Spiel-Export mit dem ausgelieferten SDK aus.
3. Verschiebe Installation und exportiertes Spiel in Pfade mit Leerzeichen/Umlauten und starte aus fremdem cwd.
4. Prüfe Update und Deinstallation an einer ausschließlich für den Test angelegten Installation; kontrolliere, dass Benutzerprojekte erhalten bleiben.
5. Speichere Manifest, Logs und Exporthash als Abnahmebeleg und kennzeichne verbleibende Hostabhängigkeiten.
6. Übernimm die detaillierten C++-Scripting-Nachweise aus EDT-010, statt dieselbe Native-Toolchain-Prüfung unabhängig zu duplizieren.

**Abnahme:**

- [ ] Ein neuer Nutzer kann den dokumentierten Grundablauf aus dem installierten Produkt ohne Source-Checkout durchführen.
- [ ] Umgezogene Exporte finden Assets und gebündelte Laufzeit eigenständig.
- [ ] Der Report unterscheidet Host-Guard-Prüfung von echter sauberer Maschine; kein unbelegtes 'standalone verified'.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Standalone-Verification.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/scripts/ci/standalone_sdk_test.py) · [Beleg 3](https://github.com/Ben-Scr/Funke/actions/runs/41534529365/job/125630786622)

<a id="task-qal-012"></a>

### QAL-012 – Vorhandene Release-Signiergates tatsächlich verifizieren

**Komplexität:** K3 · **Status:** teilweise erledigt; echte Signaturen blockiert · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 14.12.2026:** Die drei Abnahmepunkte sind ohne echtes Zertifikat belegt ([Nachprüfung](Documentation/Editor/Release-Operations.md)): Der unsignierte lokale Setup besteht nur als Testartefakt, `-RequireSignature` lehnt ihn ab. Eine mit einem Wegwerfzertifikat (nur `CurrentUser\My`, danach gelöscht) signierte Kopie wird als nicht vertrauenswürdig abgelehnt, nach Byte-Manipulation als „modified after signing". `SignInstaller.ps1` verweigert ohne Zertifikat eindeutig. Behoben: `-RequireSignature` verlangt jetzt `-ExpectedPublisher` oder `-ExpectedSignerThumbprint` („Release signing is blocked"), CI prüft zusätzlich den finalen Setup gegen den festgelegten Herausgeber; signierte Tags brauchen die Repository-Variable `FUNKE_SIGNING_PUBLISHER`. Tests: `test_release_scripts` (45), macOS-/Policy-/Release-Tests (53). **Blockiert:** echte Windows-Signaturkette mit Zeitstempel, Developer ID/Notarisierung/Gatekeeper, signierter Tag-Lauf in CI.

**Abhängigkeiten:** [QAL-003](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Voraussetzungen:** Zugriff auf den vorgesehenen Windows-Signierweg und Apple Developer ID/Notarisierung für einen signierpflichtigen Release.

**Ausgangslage:** Installer-Dokumentation fordert für signierpflichtige Windows-Releases Code Signing und für signierpflichtige macOS-Releases Developer ID plus Notarisierung. Unsigned Branch-Artefakte sind als Tests vorgesehen. Für die erste unsignierte Vorschau gilt die [versionsgebundene Ausnahmeregel](Documentation/Editor/Release-Operations.md).

**Dateien und Einstiegspunkte:**

- `Funke:scripts/SignInstaller.ps1`
- `Funke:scripts/VerifyRelease.ps1`
- `Funke:installer/macos/signing.py`
- `Funke:scripts/BuildMacInstaller.py`
- `Funke:.github/workflows/ci.yml`
- `Funke:installer/README.md`

**Anweisungen:**

1. Prüfe die vorhandenen Signier-/Verifikationspfade, ohne private Schlüssel oder Passwörter auszugeben oder in Artefakte zu schreiben.
2. Bestätige, dass signierpflichtige Releaseprofile bei fehlendem Zertifikat/Notarisierungsnachweis früh und eindeutig scheitern, während Testartefakte sichtbar unsigniert bleiben dürfen.
3. Prüfe auf Windows Signaturkette, erwarteten Herausgeber, Zeitstempel und Signatur nach finalem Packen.
4. Prüfe auf macOS Bundle-Signaturen, eingebettete Bibliotheken, Hardened Runtime soweit erforderlich sowie nach autorisiertem Notarylauf Stapling/Gatekeeper.
5. Bewahre ausschließlich öffentliche Signatur-/Verifikationsdaten und den Artefakthash im Freigabereport auf.

**Abnahme:**

- [ ] Ein Testartefakt kann nicht versehentlich als vollständig signiertes öffentliches Release passieren.
- [ ] Manipulation nach dem Signieren wird erkannt.
- [ ] Fehlende Konten/Zertifikate ergeben einen klaren blockiert-Status statt eines fingierten Signing-Pass.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/installer/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/scripts/SignInstaller.ps1) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/installer/macos/signing.py) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/.github/workflows/ci.yml)

<a id="task-qal-013"></a>

### QAL-013 – Notarisierung exportierter macOS-Spiele als optionalen Ablauf ergänzen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [QAL-012](#task-qal-012)

**Voraussetzungen:** Benötigt einen Mac und eingerichteten Apple-Developer-/Signingzugang. Ohne Zugang bleiben externe Nachweise blockiert. Einen Notarisierungsupload ausführen, wenn er Bestandteil des aktuellen Auftrags ist; bereits erteilte Autorisierung nicht erneut anfordern.

**Ausgangslage:** Known Limitations erklärt, dass macOS-Spiele derzeit ad-hoc signiert, aber nicht notarisiert sind. Das ist von der bereits vorgesehenen Notarisierung des Engine-Installers zu trennen.

**Dateien und Einstiegspunkte:**

- `Funke:Github-Docs/Documentation/Editor/Building-and-Shipping.md`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`
- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp`
- `Funke:scripts/ci/desktop_export_smoke_test.py`

**Anweisungen:**

1. Prüfe die aktuellen Spiel-Exportpfade und wähle einen optionalen Releaseprofil-/CLI-Ablauf für Developer-ID-Signierung und Notarisierung.
2. Halte ad-hoc signierte lokale Entwicklungsbuilds weiterhin nutzbar und kennzeichne ihren Status korrekt.
3. Signiere zuerst alle eingebetteten nativen Komponenten und anschließend das finale App-Bundle; ändere nach dem Signieren keine Inhalte mehr.
4. Implementiere einen sicheren Notary-/Stapling-Ablauf mit nachvollziehbaren Fehlern und führe den Upload aus, wenn der aktuelle Auftrag diesen Schritt umfasst.
5. Dokumentiere Voraussetzungen und prüfe ein exportiertes Spiel auf einem anderen Mac mit normalen Gatekeeper-Einstellungen.

**Abnahme:**

- [ ] Entwicklungs- und notarisiertes Releaseprofil sind klar getrennt.
- [ ] Das tatsächliche notarierte Spielartefakt ist auf einem zweiten Mac geprüft, sofern Zugang vorhanden ist; andernfalls bleibt die Geräteabnahme blockiert.
- [ ] Der vorhandene Editor-Installerstatus wird nicht als Nachweis für die Spieleexports verwendet.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Building-and-Shipping.md)

<a id="task-qal-016"></a>

### QAL-016 – iOS-Export auf einem physischen Gerät beweisen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** dokumentiert

**Abhängigkeiten:** QAL-023 (erledigt)

**Voraussetzungen:** Mac mit Xcode, Provisioning und physischem iOS-Testgerät.

**Ausgangslage:** Die iOS-Plattform ist vorhanden, laut Known Limitations aber noch nicht auf einem Gerät verifiziert. Ein Simulator-Smoke allein bestätigt weder Gerätesigning noch den physischen Export.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.iOS/Builder/build.py`
- `Funke:platforms/Funke.Platform.iOS/Native/iOSMain.mm`
- `Funke:platforms/Funke.ScriptRuntime.Mono/Native/MonoScriptRuntime.cpp`
- `Funke:Github-Docs/Documentation/Editor/Platform-Export-Testing.md`

**Anweisungen:**

1. Erzeuge einen echten gerätespezifischen Export der versionierten Plattformtestszene mit korrektem Bundle-Identifier und Provisioning.
2. Installiere auf dem explizit freigegebenen Testgerät und erfasse Modell, OS, Architektur, Exporthash und Toolchain.
3. Prüfe Start, interpretiertes C# inklusive relevanter Interopaufrufe, Assets, Touch, Audioinitialisierung, Speichern sowie Hintergrund-/Vordergrundwechsel.
4. Sammle Geräte-/Crashlogs und vorab festgelegte Script-/Bildbelege; behebe bestätigte Plattformfehler mit gezielten Regressionstests.
5. Aktualisiere den Verifizierungsstatus nur anhand dieses tatsächlichen Gerätereports.

**Abnahme:**

- [ ] Ein echter physischer iOS-Export aus dem geprüften Commit startet und erfüllt die definierten Laufzeitassertions.
- [ ] Signing-/Provisioningfehler sind klar diagnostiziert; Simulatorerfolg wird nicht als Geräteerfolg gezählt.
- [ ] Bei fehlendem Gerät/Konto bleibt der Task blockiert und die Dokumentation weiterhin offen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Platform-Export-Testing.md) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.iOS/Builder/build.py)

<a id="task-qal-017"></a>

### QAL-017 – iOS-Simulator als getrenntes, tatsächlich baubares Exportziel ergänzen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** QAL-023 (erledigt)

**Voraussetzungen:** Mac mit Xcode, Simulator und passenden nativen und Mono-Builds. Der physische Gerätelauf bleibt QAL-016.

**Ausgangslage:** Die vorhandene Smoke-Anleitung kann Simulator-Apps ausführen, erklärt aber ausdrücklich, dass der aktuelle iOSexport physische Geräte adressiert und einen getrennten Simulatorbuild samt passender Toolchain benötigt.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.iOS/Builder/build.py`
- `Funke:platforms/Funke.Platform.iOS/Native/CMakeLists.txt`
- `Funke:platforms/Funke.ScriptRuntime.Mono/Builder/mono_runtime.py`
- `Funke:scripts/ci/platform_export_smoke.py`
- `Funke:scripts/ci/test_ios_builder.py`

**Anweisungen:**

1. Trenne iphoneos und iphonesimulator als explizite Zielkonfigurationen einschließlich Architektur, SDK und nativer Abhängigkeiten.
2. Verhindere, dass Gerätebibliotheken in ein Simulatorbundle gemischt werden.
3. Erzeuge passende Mono-/Engineartefakte und einen echten Simulator-App-Export.
4. Starte auf einem ausdrücklich ausgewählten Simulator und führe die vorhandenen Marker-/Pixel-/Crashprüfungen aus.
5. Dokumentiere unterstützte Host-/Simulatorarchitekturen und die Grenze zur physischen Gerätevalidierung.

**Abnahme:**

- [ ] Ein Simulator-Export lässt sich ohne manuelle Binärersetzung bauen und starten.
- [ ] Falsche SDK-/Architekturkombinationen werden vor oder beim Linken eindeutig erkannt.
- [ ] Simulator und physisches iOS besitzen getrennte Statusfelder und Nachweise.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Platform-Export-Testing.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.iOS/Builder/build.py) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.iOS/Native/CMakeLists.txt)

<a id="task-qal-018"></a>

### QAL-018 – Echten WebAssembly-Export regelmäßig im Browser testen

**Komplexität:** K3 · **Status:** teilweise erledigt; Browserlauf des Reload-Schritts offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** dokumentiert

**Abhängigkeiten:** QAL-023 (erledigt)

**Voraussetzungen:** Benötigt die echte .NET-/wasm-/Emscripten-Toolchain sowie Browser mit funktionierendem WebGPU. Software- und Hardware-GPU-Prüfungen getrennt; Builds/Browserinstallation zusätzlich. Ohne Adapter bleibt der Lauf fehlgeschlagen oder blockiert.

**Ausgangslage:** Ein echter Browserharness existiert, wird aber opt-in mit bereits exportiertem Artefakt gestartet. Die regulären Buildertests ersetzen Compiler und beweisen keine ausführbare WebAssembly-Anwendung. Stand 8. Dezember 2026: Ein echter `funke build --platform Web --development` (Emscripten 5.0.6, Mono, emdawnwebgpu) einer Testszene mit C#-Marker und HarfBuzz/SheenBidi-Text lief manuell in Chrome 156 mit Hardware-WebGPU-Adapter (AMD, crossOriginIsolated): Marker `WEBSMOKE ready` erschienen, keine Konsolenfehler, Text korrekt geformt und bidi-geordnet. Dabei behoben: `ForceDeviceLoss` nutzte die Dawn-only-API `Device::ForceLoss` und brach den Webbuild. Seit 9. Dezember 2026 exportiert `scripts/dev/WebSmoke.ps1` die versionierte Testszene `Tests/WebSmoke` dreimal real und prüft sie über `platform_export_smoke.py` in Headless-Chrome 158 (AMD-Hardwareadapter): ein Positivfall und sechs Negativfälle (falscher Pixel, fehlender Marker, fehlende Assembly/HTTP 404, kein WebGPU, Script-Exception, fehlende Script-Runtime) enden wie erwartet; Web-Logs melden Fehler nun über `console.error`. Seit dem Abschluss von EDT-024 am selben Tag gehört ein zweiter Positivfall dazu (`async-loading`: asynchrones Laden ohne Threads), insgesamt acht Fälle. Offen bleiben die regelmäßige CI-Lane mit eigenem Webexport (Software-GPU), die Bindung an einen Build-Beleg (QAL-023) und ein gesonderter Hardware-GPU-Nachweis für Releases. Siehe [Platform export testing](Documentation/Editor/Platform-Export-Testing.md).

**Stand 11.12.2026:** Die CI-Lane ist eingerichtet. Der Job `web-export-smoke` in `.github/workflows/ci.yml` läuft bei jedem Push und Pull Request nach `linux-build` (`ubuntu-24.04`, mit dem dort gebauten `funke`, .NET 11 mit `wasm-tools`, Chrome, SwiftShader-Flags). Er führt `web_smoke_lane.py --adapter software --build-evidence --expected-commit $GITHUB_SHA` aus: Der ok-Export kommt aus dem Produktionsbuilder im sauberen Job-Checkout, der Laufbericht ist an Commit und Export-Hash gebunden (QAL-023). Neu zählt sein Lane-Beleg (`real_runtime_software_gpu`) im `ci-evidence`-Aggregat (`check_ci_evidence.py`, Test angepasst). Damit lässt eine rote Web-Lane das Aggregat und ein Release scheitern, und `hardware_gpu` bleibt dort `not_run`. Lokal geprüft: YAML lädt, Lane-Erfassung und Aggregat-Tests bestehen. Dieselbe Lane lief in Chrome 158 auf einem sauberen Checkout von `9cad085a` (SwiftShader). `bound-pass` bestand, ebenso `pass` (der erste `pass`-Versuch scheiterte bei vollem Datenträger an verweigerten Loopback-Verbindungen, die Wiederholung bestand). Wie verlangt scheiterten `wrong-pixel`, `missing-marker`, `no-webgpu`, `script-exception`, `no-script-runtime` und `adapter-mismatch` sowie alle fünf falschen Quittungen. Nachdem wieder Platz frei war, lief die ganze gebundene Lane neu (Export-Hash `a6263740…`). Alle 17 Fälle verhielten sich wie erwartet, auch `broken-artifact`, `async-loading`, `physics-off` und `physics-on` (`bin-int\_agent\q23\web-software-3\summary.json`). Der Hardware-GPU-Nachweis ist ein getrennter, beschrifteter Release-Schritt: `WebSmoke.ps1 -Adapter hardware -BuildEvidence -SourceRoot <sauberer Checkout>`, aufgenommen in die Release-Checkliste in `Building-and-Shipping.md`. Auf dem AMD-Adapter (RDNA 3) bestand `bound-pass` mit `hardwareCompatibilityEvidence: true`; der Software-Lauf trägt `false`. Beenden/Reload der Seite prüft der Harness weiterhin nicht. Belege: `bin-int\_agent\q23\web-software-2\`, `bin-int\_agent\q23\web-software-3\`. **Offen:** Nur ein echter GitHub-Actions-Lauf belegt, dass der Job auf dem Runner baut und besteht (Dawn-Abruf, Caches, Chrome/SwiftShader unter Linux, Laufzeit unter 150 min). Lokal ist kein Linux-Lauf möglich, Push und Remote-CI waren nicht freigegeben.

**Stand 22.12.2026:** Der Job `web-export-smoke` bestand auf einem GitHub-Linux-Runner in [CI-Lauf 49819175446](https://github.com/Ben-Scr/Funke/actions/runs/49819175446) (16.12., `83f282d3`, Software-Adapter). Der Harness prüft mit `--reload` nun auch Reload und Verlassen der Seite; die Lane nutzt das für `pass` und `bound-pass`. Die Python-Tests bestehen. **Offen:** Der Reload-Schritt lief noch in keinem echten Browser. Lokal fehlt `playwright-core`, in CI läuft er mit dem nächsten Push.

**Dateien und Einstiegspunkte:**

- `Funke:.github/workflows/ci.yml`
- `Funke:.github/workflows/platform-smoke.yml`
- `Funke:platforms/Funke.Platform.Web/Builder/build.py`
- `Funke:platforms/Funke.Platform.Web/Builder/preview.py`
- `Funke:scripts/ci/platform_export_smoke.py`
- `Funke:Github-Docs/Documentation/Editor/Platform-Export-Testing.md`

**Anweisungen:**

1. Erzeuge aus einer versionierten Testszene einen tatsächlichen Webexport statt eines Dummy-Artefakts.
2. Binde dessen Hash/Commit an den Browserjob und prüfe Scriptmarker, Canvaspixel, Fehlerkonsole und Beenden/Reload.
3. Beziehe fehlende WebGPU-Unterstützung, Assetfehler und Script-Exceptions als Negativfälle ein.
4. Lasse zunächst eine softwarebasierte CI-Lane regelmäßig laufen und ergänze einen gesonderten Hardware-GPU-Browsernachweis für Releases.
5. Speichere Browser-/Adapterversion, Bild, Konsole und Resultat; akzeptiere keine Screenshots aus älteren Läufen.

**Abnahme:**

- [x] Der Job führt die echten erzeugten WebAssembly-/C#-Artefakte aus. ([CI-Lauf 49819175446](https://github.com/Ben-Scr/Funke/actions/runs/49819175446), 16.12.2026)
- [x] Falsche Pixel, fehlende Marker und Browserfehler führen zuverlässig zum Fehler. (11.12.2026: `wrong-pixel`, `missing-marker`, `no-webgpu`, `script-exception` und `no-script-runtime` und `broken-artifact` scheiterten im vollständigen gebundenen Lauf auf SwiftShader; `bin-int\_agent\q23\web-software-3\summary.json`)
- [x] Ein bestandener Software-GPU-Test wird nicht als Hardwarekompatibilitätsbeweis ausgegeben. (`gpu.hardwareCompatibilityEvidence: false` im Software-Lauf, `true` nur im getrennten Hardware-Lauf; das CI-Aggregat führt `hardware_gpu` als `not_run`)

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Platform-Export-Testing.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/.github/workflows/platform-smoke.yml) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/scripts/ci/platform_export_smoke.py) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.Web/Builder/build.py)

<a id="task-qal-021"></a>

### QAL-021 – Mono-Interpretergrenzen mit Messungen und Kompatibilitätstests quantifizieren

**Komplexität:** K3 · **Status:** teilweise erledigt (Desktop-JIT und Web gemessen); Android/iOS offen · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 14.12.2026:** Fixture `Tests/MonoBench` und Lane `scripts/dev/MonoBench.ps1` (`mono_bench_lane.py`, 4 Tests). 10 frische Läufe je Ziel, abwechselnd, auf Ryzen 9 7900X / RX 7800 XT: Desktop-CoreCLR (Dist, .NET 10.0.14) gegen Web-Mono-Interpreter in Headless-Chrome 158. Web/Desktop: Rechnen und Engine-Aufrufe etwa 5×, Allokation 17×, System.Text.Json 28× langsamer; ein Update mit Transform-Zugriff kostet auf Web etwa 1,1 µs je Entity (Desktop 0,27 µs). Kulturprüfungen mit festen Sollwerten bestanden auf beiden Zielen in allen 20 Läufen; auf Web ergibt `double.TryParse("1,5")` 15, benannte Kulturen werfen. Web-AOT baut nach Rooting, stürzt aber in `ScriptEngine::LoadCoreAssembly` ab; nichts ausgeliefert. Rohdaten unter `Tests/MonoBench/results/`, Bericht [Mono-Interpreter-Messungen](Documentation/Scripting/Mono-Interpreter-Measurements-2026-12.md). Offen: Android (kein Gerät verbunden), iOS, weitere Browser und Telefone.

**Abhängigkeiten:** [QAL-016](#task-qal-016), [QAL-018](#task-qal-018)

**Voraussetzungen:** Laufzeitmessungen benötigen echte Zielbrowser/iOS-Geräte und repräsentative Gerätehardware. Keine Smartphone-/Desktop-Zeiten erfinden; fehlende Ziele bleiben unvermessen. Wiederholte Messläufe zusätzlich.

**Ausgangslage:** iOS und Web verwenden laut Dokumentation interpretiertes C#; kultursensitive Formatierung nutzt außerhalb des Desktops invariante Regeln. Der Audit liefert keine belastbaren plattformspezifischen Geschwindigkeitswerte.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.ScriptRuntime.Mono/Native/MonoScriptRuntime.cpp`
- `Funke:platforms/Funke.ScriptRuntime.Mono/Builder/mono_aot.py`
- `Funke:platforms/Funke.ScriptRuntime.Mono/Builder/dotnet_wasm.py`
- `Funke:Github-Docs/Documentation/Editor/Platform-Packages.md`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`

**Anweisungen:**

1. Erstelle wenige identische repräsentative Workloads für Scriptupdates, Interop, Allokation und Asset-/Serializepfade.
2. Messe Desktop-JIT und verfügbare Mono-Ziele mit warmem/cold start, Laufzeit, Peak-Speicher und vollständiger Hardware-/Buildbeschreibung.
3. Prüfe kultursensitive Anzeige und Datenpersistenz mit festgelegten erwarteten invarianten Ergebnissen.
4. Untersuche einen zulässigen AOT-/Hybridpfad nur für ein konkret unterstütztes Target und dokumentiere Toolchain-/Reflectiongrenzen.
5. Leite aus Messungen praktische Budgets und priorisierte Optimierungen ab statt pauschaler Geschwindigkeitsversprechen.

**Abnahme:**

- [ ] Vergleiche nennen reale Hardware, Buildtyp, Datengröße und Streuung.
- [ ] Dokumentation unterscheidet gemessene Interpretergrenzen von optionalen noch nicht gelieferten Optimierungen.
- [ ] Formatierung und persistierte Daten bleiben auf den geprüften Zielen konsistent.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.ScriptRuntime.Mono/Native/MonoScriptRuntime.cpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.ScriptRuntime.Mono/Builder/mono_aot.py)

<a id="task-qal-028"></a>

### QAL-028 – Paketupdate-Rollback und verbleibende Plattformpfade abnehmen

**Komplexität:** K3 · **Status:** teilweise erledigt; Restarbeit offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** prüfen

**Stand 22.12.2026:** Linux besteht jetzt (WSL2, Ubuntu 26.04): 9/9 Fehlerfälle und gültiges Update; Windows mit demselben Harness erneut bestanden. Dabei behoben: Nach dem Rollback eines Release mit nativer Schicht scheiterte jeder weitere Paketbau unter Linux, weil verwaiste Projektdateien mitgebaut wurden (`FunkeProjectBuild.cpp`). Offen bleiben macOS und ein echter entfernter SMB-Server. [Lauf](Documentation/Packages/Update-Rollback-Verification-2026-12.md#linux-run-on-22-december-2026)

**Stand 14.12.2026:** Windows nach dem Umzug nach `Funke-Tooling` erneut bestanden: 8/8 Fehlerfälle plus gültiges Update lokal, auf `\\localhost\C$` und auf einem gemappten Laufwerk. Behoben: premake beta5 legte UNC-Ordner auf dem lokalen Laufwerk an (`premake/compat.lua`, Test `test_premake_unc_paths.py`), und der In-Process-Compiler fiel auf gemappten Laufwerken bei jedem Recompile auf `dotnet build` zurück (`ScriptBuiltInHosts.cpp`; der Harness meldet das jetzt als `script-compiler-path-mismatch`). Offen bleiben Linux/macOS und ein echter entfernter SMB-Server.

**Stand 13.12.2026:** Der vollständige Rollback über den Editor-Updatedialog besteht unter Windows erneut für alle 8 Fehlerfälle. [Stand](Documentation/Packages/Update-Rollback-Verification-2026-12.md)

- [ ] Editor-Update-Rollback (`scripts/ci/package_update_rollback_test.py`) auf Linux/macOS mit einem Build des aktuellen Stands ausführen; unter Windows nach dem Umzug nach `Funke-Tooling` erneut ausführen. Netzwerkpfad: premake 5.0.0-beta5 kann unter `\\localhost\C$` keine Paket-Workspaces erzeugen – Workaround (lokal generieren) oder premake-Fix entscheiden, dann den Harness auf UNC/gemapptem Laufwerk wiederholen.

**Verbleibende Arbeit und Abnahme:**

- [ ] Vollständigen Rollback über den Editor-Updatedialog mit aktuellem Build sowie die vorgesehenen POSIX-/Netzwerkpfade prüfen. Für den neuen Stand bei Bedarf die vorhandenen Transport- und Junction-Fixtures wiederverwenden. [Bereits geprüfte Windows-Fälle und Grenzen](Documentation/Packages/Download-Verification-2026-11.md).

**Dateien und Einstiegspunkte:**

- `Funke:Funke-PackageTool/Program.cs`
- `Funke:Funke-Engine/src/Packages/GitHubSource.cpp`
- `Funke:Funke-EditorCore/src/Editor/FunkePackageInstaller.cpp`
- `Funke:Funke-EditorCore/src/Project/BuildOutputSafety.hpp`
- `Funke:Tests/Funke-Editor-Tests/src/BuildOutputSafetyTests.cpp`
- `Funke:Tests/Funke-Editor-Tests/src/FunkePackageInstallerTests.cpp`
- `Funke:installer/windows/dependencies.lock.json`

<a id="task-qal-029"></a>

### QAL-029 – Lizenzinventare der tatsächlichen Artefakte und unklare Beispielprojektlizenzen klären

**Komplexität:** K3 · **Status:** Inventar erstellt; Entscheidungen offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** bestätigt

**Stand 14.12.2026:** [Lizenzinventar](Documentation/Editor/License-Inventory-2026-12.md#follow-up-of-14-december-2026) und [SDK-Prüfung](Documentation/Editor/License-Inventory-2026-12.md#sdk-notice-verification-on-14-december-2026). Die Unicode-Lizenz ist in SDK, ZIP, Installer-Payload, beiden Runtimes und einem Windows-Export belegt. Der Validator verlangt sämtliche fest hinterlegten Lizenztexte. Premake und die mitgelieferten Bibliotheken wurden für Windows und Linux geprüft. Die Dokumentation verzeichnet den Austausch der Standardtexturen und den Herkunftsnachweis für Noto Sans CJK.

**Prüfstand (7.12.2026):** Das [Lizenzinventar](Documentation/Editor/License-Inventory-2026-12.md) erfasst die beta.1-Artefakte zu `67e570bf`: Windows-Editor-ZIP und macOS-Archiv entpackt, Linux-`.run` und macOS-`.dmg` über ihre Manifeste. Den Windows-Setup konnte 7-Zip nicht öffnen. Es enthält 25 Komponenten mit Versionen und Pins, dazu die Datei-Hashes der Lizenztexte als [JSON](Documentation/Editor/Evidence/license-inventory-beta1-67e570bf.json). In `THIRD_PARTY_LICENSES.md` wurden belegte Lücken korrigiert: das LZ4-Copyright, die Dateinamen für Linux und macOS, Premake (ausgeliefert, bisher nicht aufgeführt) und die Angabe zu den Dawn-Drittanbieterlizenzen.

**Offene Entscheidungen und Restarbeit:**

- [ ] Die offenen .NET-Lizenzentscheidungen für gebündelte Laufzeiten klären und die tatsächlich exportierten Texte gegen das jeweilige Runtime-Pack prüfen.
- [x] Die Premake-Nachweise um die macOS-Binärdatei ergänzen ([Prüfung vom 22.12.2026](Documentation/Editor/License-Inventory-2026-12.md#macos-premake-check-on-22-december-2026)).
- [ ] Die Lizenztexte der nächsten Release-Artefakte abgleichen.
- [ ] Weitergabebedingungen der mitgelieferten .NET-SDK- und VC++-Installer sowie die Lizenz von Inno Setup prüfen; die fünf mitgelieferten Pakete erhalten eigene Lizenztexte.
- [ ] Herkunft und Nutzungsbedingungen der Plattformsymbole dokumentieren.
- [ ] Aetherwild 1.0.1 steht in der Asset Library weiterhin auf NOASSERTION und lässt sich importieren. Bis der Rechteinhaber eine Lizenz dokumentiert, bleibt das Paket ungeklärt und von jeder Freigabe ausgenommen.

**Voraussetzungen:** Fehlende Rechte-/Lizenzentscheidungen des jeweiligen Rechteinhabers blockieren eine öffentliche Weiterverteilung; der Agent darf keine fremde Lizenz erfinden. Prüfung des fertigen Artefakts benötigt dessen Build.

**Ausgangslage:** MIT-Lizenz und Third-Party-/Fontinventare sind vorhanden. Root fand im Asset-Library-Katalog einen Aetherwild-Eintrag mit NOASSERTION; das ist eine ungeklärte Lizenzangabe, kein Nachweis unerlaubter Inhalte. Finale Binärinventare wurden nicht vollständig rechtlich geprüft.

**Dateien und Einstiegspunkte:**

- `Funke:LICENSE.txt`
- `Funke:THIRD_PARTY_LICENSES.md`
- `Funke:Funke-Runtime/FunkeAssets/Fonts/LICENSES.md`
- `Funke:installer/README.md`
- `Funke-AssetLibrary:index.json`

**Anweisungen:**

1. Erzeuge aus tatsächlichen Engine-/Spiel-/Installerartefakten eine Liste verteilter nativer, verwalteter, Font- und Assetbestandteile samt vorhandenen Lizenz-/NOTICE-Dateien.
2. Vergleiche diese Liste mit THIRD_PARTY_LICENSES und den Quellversionen; prüfe insbesondere transitive Dawn-/Mono/.NET-Bestandteile anhand ihrer tatsächlichen Bedingungen.
3. Untersuche für NOASSERTION-Projekte die vorhandenen LICENSE-Dateien und kläre fehlende Angaben mit dem Rechteinhaber, statt automatisch MIT einzutragen.
4. Verhindere die als freigegeben beworbene Veröffentlichung eines ungeklärten Pakets, bis die jeweilige Nutzungs-/Weitergabebasis dokumentiert ist.
5. Bewahre die geprüfte Lizenzinventarliste zusammen mit Version und Artefakthash auf.

**Abnahme:**

- [ ] Die veröffentlicht werden sollenden Artefakte enthalten die für ihre tatsächlichen Bestandteile erforderlichen Lizenzhinweise nach überprüfter Grundlage.
- [ ] NOASSERTION ist entweder durch belegte Lizenzangaben ersetzt oder bleibt sichtbar ungeklärt und von einer Freigabe ausgenommen.
- [ ] Keine automatisch erfundene Rechteübertragung oder pauschale Aussage vollständiger rechtlicher Unbedenklichkeit.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/THIRD_PARTY_LICENSES.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Runtime/FunkeAssets/Fonts/LICENSES.md) · [Beleg 3](https://github.com/Ben-Scr/Funke-AssetLibrary/blob/555cc0fdae1f015fba9517ee197260c11a7bf403/index.json)

## Aufträge mit Komplexität K4

<a id="task-ain-006"></a>

### AIN-006 – Behavior-Tree-Assets und visuellen Debugger ergänzen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** vorgeschlagen

**Abhängigkeiten:** [AIN-005 (erledigt)](Documentation/Engine-Core/Navigation-and-Worlds.md#running-a-behavior-tree-from-c)

**Voraussetzungen:** Neue Engine-/Paketfunktionen benötigen zusätzlich passende native Builds und praktische Szenenprüfung.

**Ausgangslage:** Ein allgemeiner Behavior-Tree-Editor wurde nicht nachgewiesen; er baut auf einer klaren Runtime auf.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Editor/src/Gui/ (AI-Editor neu)`
- `Funke:Github-Docs/Documentation/Assets/Data-Assets.md`

**Anweisungen:**

1. Serialisiere Trees mit stabilen Node-IDs, Parametern und Blackboard-Schema.
2. Baue einen Editor mit Validierung von Zyklen, fehlenden Actions und Typfehlern; verwende Undo/Redo und existierende Assetservices.
3. Zeige im Playmodus aktive Knoten und Blackboardwerte an, ohne versehentlich Laufzeitwerte in authored Assets zu speichern.
4. Prüfe Kopieren, Referenzumbenennung, Reload und einen Versionswechsel des Schemas.

**Abnahme:**

- [ ] Ein Tree ist als Asset reproduzierbar speicherbar und exportierbar.
- [ ] Ungültige Graphen werden vor Ausführung erklärt.
- [ ] Debuganzeige und Editzustand bleiben sauber getrennt.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Assets/Data-Assets.md)

<a id="task-gfx-003"></a>

### GFX-003 – Native Mixer-Busse und eine kleine DSP-Effektkette ergänzen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** vorgeschlagen

**Abhängigkeiten:** keine; laufende OneShots folgen ihrer Gruppe seit GFX-002 über `AudioOneShot`-Handles ([Audio-Scripting](Documentation/Scripting/Scripting.md#what-scripts-can-do-the-api)).

**Ausgangslage:** Das verfügbare Mixer-Paket verwaltet Gruppenpegel, Mutes, Fades und Snapshots. Eine echte DSP-Buspipeline mit Effektrouting ist in der geprüften Implementierung nicht vorhanden.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.AudioMixer/Source/AudioMixerGraph.cs`
- `Funke:Funke-Engine/src/Audio/AudioManager.cpp`
- `Funke:Funke-Engine/src/Audio/IAudioBackend.hpp`

**Anweisungen:**

1. Lege als ersten Umfang Master/Music/SFX-Busse, Parent-Routing und einen Low-Pass-Effekt fest; verschiebe komplexe Reverb-/Sidechain-Systeme in eigene Folgetasks.
2. Integriere die Busstruktur in das Audiobackend und halte Allokationen, Dateizugriffe und blockierende Locks aus dem Audiocallback.
3. Definiere sichere Main-Thread-zu-Audiothread-Parameterupdates sowie Verhalten bei Geräte-Neustart und Play/Stop.
4. Verbinde die vorhandene Gruppen-API mit der nativen Struktur und speichere Routing/Parameter versioniert.
5. Prüfe Kanalformate, stille Busse, schnelle Parameteränderungen und Fehler beim Effektaufbau.

**Abnahme:**

- [ ] Alle Quellen, Streams und OneShots können auf einen Bus geroutet werden.
- [ ] Der definierte Low-Pass beeinflusst nur den zugeordneten Bus und dessen korrekten Parentpfad.
- [ ] Kein Audiothread-Deadlock und keine verlorenen Zuordnungen bei wiederholtem Start/Stop; verbleibende DSP-Lücken sind dokumentiert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.AudioMixer/Source/AudioMixerGraph.cs) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Audio/AudioManager.cpp)

<a id="task-gfx-018"></a>

### GFX-018 – FBX-Import über klar begrenzten, lizenzierten Importpfad ergänzen

**Komplexität:** K4 · **Status:** teilweise erledigt; macOS-Lauf fehlt · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [GFX-017 (erledigt)](Documentation/Engine-Core/3D-Asset-Workflow-Verification.md)

**Voraussetzungen:** Lizenzierte Importbibliothek, Plattformbuilds und GPU-/Importfixtures.

**Stand 22.12.2026:** Der Import ist umgesetzt ([3D](Documentation/Engine-Core/3D.md)). Die FBX-Fixtures bestehen in CI unter Windows (1300 Testfälle) und Linux (1293), Lauf 51099922623, Commit `882f17ff`. Die macOS-Jobs dieses Laufs bekamen keine Maschine. Offen ist nur der bestandene macOS-Lauf derselben Tests.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/MeshAsset.cpp`
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`
- `Funke:THIRD_PARTY_LICENSES.md`

**Anweisungen:**

1. Vergleiche für einen festgelegten Minimalumfang einen direkten FBX-Importer mit einem dokumentierten Konvertierungspfad nach glTF.
2. Wähle eine mit Funke-Verteilung und Zielplattformen kompatible Abhängigkeit und halte deren Lizenz fest.
3. Implementiere zunächst statische Meshes, Achsen-/Einheitenumrechnung, UVs und Materialzuordnung; kennzeichne Skelett-/Animationsumfang explizit.
4. Erstelle kleine selbst erzeugte FBX-Fixtures und prüfe Scale, Handedness, Pivot und normale/negative Skalierung.
5. Dokumentiere reproduzierbare Fehler für nicht unterstützte FBX-Varianten.

**Abnahme:**

- [ ] Der definierte FBX-Minimalumfang funktioniert auf der vorgesehenen Desktopmatrix (Windows und Linux bestanden, macOS offen).
- [x] Material-/Transformzuordnung stimmt für die Referenzdateien.
- [x] Nicht implementierte Animation-/Formatvarianten werden nicht als unterstützt beworben.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L265-L269) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/MeshAsset.cpp)

<a id="task-gfx-042"></a>

### GFX-042 – Begrenzte Partikelkollisionen und ereignisbasierte Subemitter einführen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** GFX-030 (erledigt; siehe [Vertragsdokumentation](Documentation/Editor/Verified-Contracts-2026-11.md))

**Ausgangslage:** Partikelkollisionen und Subemitter fehlen. Die vorhandene CPU-Simulation aktualisiert Position/Geschwindigkeit/Lebenszeit direkt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Components/Graphics/ParticleSystem3DComponent.cpp`
- `Funke:Funke-Engine/src/Systems/Particle3DUpdateSystem.cpp`
- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp`

**Anweisungen:**

1. Definiere zuerst Plane- oder Raycast-Kollisionen mit einem festen Querybudget statt unbeschränkter Physik pro Partikel.
2. Ergänze Bounce, Damping und Kill-Verhalten mit eindeutigen Einheiten.
3. Füge Spawn-/Death-/Collision-Ereignisse und begrenzt verschachtelbare Subemitter hinzu.
4. Verhindere unendliche Emissionsketten und definiere Quality-Scaling.
5. Teste schnelle Partikel, Budgetüberschreitung, Parentzerstörung und wiederholtes Play/Stop.

**Abnahme:**

- [ ] Kollisionen halten den festgelegten Query-/Emissionsrahmen ein.
- [ ] Ein zyklischer Subemittergraph wird abgelehnt oder sicher begrenzt.
- [ ] Events erfolgen nicht doppelt und bleiben bei deaktivierten Systemen kontrolliert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Components/Graphics/ParticleSystem3DComponent.cpp#L90-L117) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L270)

<a id="task-gfx-059"></a>

### GFX-059 – Indirektes Licht (Licht-Bounce) in einem begrenzten Verfahren ergänzen

**Komplexität:** K4 · **Status:** teilweise erledigt · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** Nutzerbericht (Ozean-/Strandszene, 18.12.2026)

**Abhängigkeiten:** sinnvoll nach GFX-058 (erledigt) (AO) und GFX-022 (erledigt) (Environment-Licht).

**Ausgangslage:** Indirektes Licht gibt es nicht. Verschattete Flächen erhalten nur das konstante bzw. hemisphärische Ambient, kein von sonnigem Sand oder Wänden zurückgeworfenes Licht. Schattenbereiche wirken dadurch einfarbig blau statt warm aufgehellt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`, Standard-PBR im Shader-Prelude
- Lichtkomponenten und Szeneneinstellungen (Serialisierung, Inspector)
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`

**Anweisungen:**

1. Verfahren auswählen und begründen, passend zu WebGPU, Mobile und dynamischen Welten (gegrabene Löcher, Voxel). Kandidaten: Light Probes bzw. Irradiance-Volume aus der Szene gebacken (Editor-Bake, statisch) oder Screen-Space-Indirect-Diffuse über Szenenfarbe und -tiefe (dynamisch, nur Sichtbares). Kein volles Echtzeit-GI.
2. Das gewählte Verfahren als Qualitätsstufe umsetzen, Standard aus, bestehende Szenen pixelgleich.
3. Custom-Mesh3D-Shader erhalten das indirekte Diffuslicht als Eingabe, damit eigene Beleuchtungsmodelle es nutzen.
4. Grenzen dokumentieren (statische Bakes bei veränderter Geometrie, Bildschirmrand bei Screen-Space).

**Stand 18.12.2026:** Gewählt: Screen-Space-Indirect-Diffuse (ein Bounce), weil es ohne Bake mit gegrabenen Löchern und Voxeln mitgeht, im WebGPU-Forward-Renderer nur Fullscreen-Pässe in halber Auflösung braucht und den AO-Prepass (GFX-058) mitbenutzt; Light-Probes/Irradiance-Volumes wären bei veränderter Geometrie veraltet. Projekteinstellung `indirectDiffuse` Off/Low/High (Standard Off) mit `indirectDiffuseIntensity` (1) und `indirectDiffuseRadius` (5 m) in `GraphicsSettings`, `project.json`, Project Settings → Graphics → 3D Rendering → Indirect Light, C++ `RenderSettings::SetIndirectDiffuse*`, C# `RenderSettings.IndirectDiffuse*` (über den bestehenden AO-Binding-Aufruf mit 6 statt 3 Werten, kein neuer Interop-Slot). `Funke-Engine/src/Graphics/Renderer3DIndirect.cpp`: der AO-Prepass läuft auch bei AO Off (`AmbientOcclusionRequest::Prepass`); je Pixel 2 (Low) bzw. 4 (High) kosinusverteilte Strahlen mit 8/12 Schritten über die Prepass-Tiefe; Treffer lesen ihr Licht aus der Historie (opaker Farbstand des Vorframes in halber Auflösung, Tone Mapping/Nebel/Belichtung zurückgerechnet, tiefengeprüft in die Kamera des Vorframes reprojiziert); festes 4×4-Muster, 4×4- und breiter Tiefen/Normalen-Blur; Fehlstrahlen addieren nichts (Ambient/Environment bleibt Rückfall). Gruppe 0 Binding 11 + `frame.indirectDiffuse`; `mesh`-WGSL `screenIndirectDiffuse` und Mesh3D-Prelude `in.indirectDiffuse` (von `fnk_shade` automatisch addiert) im Gleichschritt; Mesh3D reserviert jetzt 6 Texturen. Bei aktivem Setting rendert die 3D-Ansicht über das Offscreen-Ziel (wie SSR). Nachweise: Testprojekt `bin-int/_agent/GiTest` (`Tools/gen.py`, `Evidence/`): rote Wand färbt den verschatteten Boden (55,77,86 → 155,89,91), Grubenwände werden warm, Custom-Mesh3D-Box identisch zur Standardbox; Off pixelgleich zum Build vor der Änderung (Wand- und Grubenansicht, 0 abweichende Pixel); Kamera-Schwenk 4 cm/1°: Anteil Pixel mit zeitlichem Flackern (2. Differenz > 8) High ≤ Off (0,42 % vs 0,50 % im Bounce-Bereich); mit AO und MSAA geprüft; Editor-Game-View. Doctests „Graphics settings keep indirect diffuse light off…“, Projekt-Roundtrip, GPU-Test „GPU indirect light bounces a glowing wall's colour…“ (Engine 1293/1293 inkl. GPU, Editor ok), xUnit 7/7, Skills ok. Kosten Desktop RX 7800 XT 1080p: Low 0,21 ms, High 0,47 ms GPU (+0,026 ms Meshpass, +0,027 ms Offscreen-Blit). **Offen:** Messung auf Android — das Pixel 9a (`55021JEBF04033`) war während der Arbeit nicht per adb erreichbar (über 15 min keine Geräte gelistet); das APK liegt unter `bin-int/_agent/GiTestAndroid/GiTest.apk` (Probe `GiProbeConfig.Hold = -2` wechselt alle 15 s Off/Low/High). [Indirect light](Documentation/Engine-Core/3D.md#indirect-light)

**Abnahme:**

- [x] Eine Referenzszene (sonniger Sand neben einer Grube, farbige Wand) zeigt sichtbar zurückgeworfenes Licht im Schatten.
- [ ] Ausgeschaltet ist die Ausgabe pixelgleich; Kosten auf Desktop und Android gemessen. (Pixelgleich und Desktop belegt; Android offen, Gerät nicht verbunden.)

<a id="task-net-012"></a>

### NET-012 – NAT-Punchthrough mit definiertem Fallback prüfen und integrieren

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [NET-011](#task-net-011)

**Voraussetzungen:** Tests benötigen unterschiedliche Netze und einen Rendezvousdienst; ohne diese bleiben praktische Internetfälle offen.

**Ausgangslage:** Das Paket dokumentiert fehlendes NAT-Punchthrough, obwohl der eingebundene Transportcode entsprechende Drittanbieterbausteine enthalten kann. Vorhandene Dateien sind kein fertig integrierter Dienst.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Networking/Source/ThirdParty/LiteNetLib/NatPunchModule.cs`
- `Funke-PackageRegistry:packages/Funke.Networking/Source/Internal/UdpTransport.cs`

**Anweisungen:**

1. Prüfe die tatsächlich eingebundene Version und welche Rendezvous-/Punchthrough-APIs nutzbar sind.
2. Definiere einen authentisierten Rendezvousablauf mit Zeitlimits und Schutz vor missbräuchlicher Fremdadressverwendung.
3. Integriere kontrollierte Verbindungsversuche und falle bei nicht unterstütztem NAT auf Relay oder eine klare Fehlermeldung zurück.
4. Teste unterschiedliche Netze/NAT-Typen; localhost oder zwei Prozesse im selben LAN reichen als Internetnachweis nicht.
5. Dokumentiere nicht lösbare Fälle wie bestimmte Carrier-/symmetrische NAT-Konfigurationen.

**Abnahme:**

- [ ] Verbindungsversuche enden deterministisch mit Verbindung oder verständlichem Fallback.
- [ ] Erfolgreiche Tests benennen die geprüften Netzbedingungen.
- [ ] Es wird keine universelle Portfreigabe-Freiheit versprochen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Networking/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Networking/Source/ThirdParty/LiteNetLib/NatPunchModule.cs)

<a id="task-qal-015"></a>

### QAL-015 – Android-ABI-Grenzen explizit machen und zusätzliche Architektur gezielt ausbauen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** QAL-014 (erledigt)

**Voraussetzungen:** Passende Dawn-, SDL-, Mono- und native Paketartefakte sowie Gerät oder Emulator für die neue ABI.

**Ausgangslage:** Known Limitations nennt arm64-v8a als einzige aktuelle Androidarchitektur. Zusätzliche ABIs sind eine Funktionserweiterung, kein bestehender arm64-Bug.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.Android/Builder/android_toolchain.py`
- `Funke:platforms/Funke.Platform.Android/Builder/android_libraries.py`
- `Funke:platforms/Funke.Platform.Android/Builder/android_bundle.py`
- `Funke:platforms/Funke.Platform.Android/Native/CMakeLists.txt`
- `Funke:scripts/ci/test_android_builder.py`

**Anweisungen:**

1. Prüfe ABI-Annahmen in Toolchain, Mono-/Dawnartefakten, APK/AAB-Packaging und Paketauflösung.
2. Lege zunächst die unterstützte ABI-Matrix und klare Fehlermeldungen für nicht unterstützte Kombinationen fest.
3. Erweitere für eine konkret benannte nächste ABI, bevorzugt einen tatsächlich verfügbaren Emulator-/Testgerätefall, sämtliche erforderlichen Build- und Bibliothekspfade.
4. Prüfe, dass kein arm64-Binary irrtümlich unter einem anderen ABI-Verzeichnis landet und abhängige native Pakete dieselbe Architektur liefern.
5. Führe die vollständige echte Androidabnahme für jede neu deklarierte ABI durch; dokumentiere verbleibende Architekturen weiter als nicht unterstützt.

**Abnahme:**

- [ ] Aktuelle arm64-Exports bleiben funktionsfähig.
- [ ] Eine zusätzlich deklarierte ABI besitzt echte passende Bibliotheken und einen bestandenen Laufzeitnachweis.
- [ ] Nicht unterstützte ABIs scheitern vor teurem Build mit einer konkreten Meldung.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.Android/Builder/android_toolchain.py) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.Android/Builder/android_libraries.py)

<a id="task-qal-020"></a>

### QAL-020 – Web-Jobausführung transparent machen und optionalen Threadmodus entwickeln

**Komplexität:** K4 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [QAL-018](#task-qal-018)

**Voraussetzungen:** Benötigt einen Browser/Server mit den Voraussetzungen für SharedArrayBuffer beziehungsweise den gewählten Threadmechanismus. Isolation-/Headerbereitstellung und Webneubauten zusätzlich; fehlende Browserfähigkeit muss einen getesteten sequentiellen Fallback ergeben.

**Ausgangslage:** Known Limitations dokumentiert, dass Jobs im aktuellen Browserbuild sequentiell laufen. Ein Threadmodus wäre eine neue Fähigkeit; die vorhandene sequentielle Ausführung ist nicht per se falsch.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.Web/Builder/build.py`
- `Funke:platforms/Funke.Platform.Web/Builder/preview.py`
- `Funke:platforms/Funke.Platform.Web/Native/WebMain.cpp`
- `Funke:platforms/Funke.Platform.Web/Template/dotnet/main.js`
- `Funke:Github-Docs/Documentation/Editor/Platform-Packages.md`

**Anweisungen:**

1. Erfasse die vorhandenen Job-/Runtimeanforderungen und stelle die tatsächlich verfügbare Parallelität über eine Capability dar.
2. Bewahre einen korrekten sequentiellen Fallback und teste darin Abhängigkeiten/Completion ohne Desktopannahmen.
3. Entwickle einen expliziten optionalen Web-Threadbuild einschließlich erforderlicher nativer/Mono-Konfiguration und Serverheader.
4. Prüfe Start und Fehlerdiagnosen bei vorhandener und fehlender Cross-Origin-Isolation; schalte nicht stillschweigend in einen inkorrekten Zustand.
5. Messe einen identischen realen Jobworkload in beiden Modi, um Nutzen und Overhead zu belegen.

**Abnahme:**

- [ ] Das Spiel kann zur Laufzeit korrekt feststellen, ob Parallelität verfügbar ist.
- [ ] Sequentieller und optional paralleler Modus liefern gleiche fachliche Ergebnisse.
- [ ] Der Threadmodus wird nur für tatsächlich getestete Browser-/Hostingkombinationen als unterstützt dokumentiert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Platform-Packages.md) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.Web/Builder/build.py)

<a id="task-qal-022"></a>

### QAL-022 – Optionales Web-Trimming mit nachgewiesener Script-/Reflectionkompatibilität anbieten

**Komplexität:** K4 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [QAL-018](#task-qal-018)

**Voraussetzungen:** Erfordert echte Webexport- und Browsertests; Linker-/Wasmneubauten zusätzlich. Kein Größen-/Startzeitgewinn als erwiesen ausgeben, bevor Original und getrimmtes Artefakt gemessen wurden.

**Ausgangslage:** Die Dokumentation nennt die ungetrimmte Klassenbibliothek des aktuellen Webexports als Grenze. Funke nutzt Script-/Paketentdeckung und Reflection, deren Nutzung ein Trimmer erhalten muss.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.ScriptRuntime.Mono/Builder/dotnet_wasm.py`
- `Funke:platforms/Funke.Platform.Web/Builder/build.py`
- `Funke:platforms/Funke.Platform.Web/Template/dotnet/main.js`
- `Funke:Funke-ScriptCore/Source/Funke/Interop/PackageScriptRegistry.cs`
- `Funke:Github-Docs/Documentation/Editor/Platform-Packages.md`

**Anweisungen:**

1. Erfasse dynamisch entdeckte Script-/Pakettypen und Reflectionpfade, die beim Trimming erhalten bleiben müssen.
2. Führe ein optionales Releaseprofil mit passenden Deskriptoren/Annotations beziehungsweise generierten Registrierungen ein.
3. Teste die tatsächlich benötigten Scriptlebenszyklen, Paketregistrierung, Serialisierung und Fehlerausgaben im getrimmten Browserexport.
4. Vergleiche Downloadgröße, dekomprimierte Größe, Startzeit und Speicher mit demselben ungetrimmten Projekt.
5. Bewahre einen klar benannten kompatiblen ungetrimmten Fallback und dokumentiere Grenzen statt Compilerwarnungen pauschal auszublenden.

**Abnahme:**

- [ ] Eine repräsentative getrimmte Anwendung erfüllt dieselben Fachassertions wie der ungetrimmte Export.
- [ ] Reflection-/Linkerwarnungen sind bewertet; fehlende Typen/Methoden werden in Regressionstests sichtbar.
- [ ] Der tatsächliche Größengewinn und zusätzliche Voraussetzungen sind angegeben.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.ScriptRuntime.Mono/Builder/dotnet_wasm.py) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Platform-Packages.md)

<a id="task-qal-024"></a>

### QAL-024 – Desktop-Crossexport über explizite Zielbuilder statt stiller Hostannahmen ermöglichen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [QAL-008](#task-qal-008), [QAL-009](#task-qal-009)

**Voraussetzungen:** Umfasst einen ersten klar begrenzten Mehrhost-Buildpfad, keine universelle Crosscompilation. Zielworker, SDKs, Runnerbereitstellung und mehrere vollständige Builds zusätzlich; neue Remote-/CI-Ausführung nur mit vorhandener Autorisierung.

**Ausgangslage:** Desktopspiele werden derzeit ausschließlich für die Plattform des Editors exportiert. Dies ist eine dokumentierte Fähigkeitseinschränkung, kein Beweis fehlerhafter Hostexports.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Project/PlatformPackages.cpp`
- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp`
- `Funke:.github/workflows/ci.yml`
- `Funke:Github-Docs/Documentation/Editor/Building-and-Shipping.md`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`

**Anweisungen:**

1. Definiere Ziel-OS/Architektur/Toolchain explizit im Exportauftrag und verhindere früh inkonsistente Host-/Targetkombinationen.
2. Kapsle vorhandene plattformeigene Builder so, dass ein versionierter Projekt-/Paketstand an einen passenden Zielworker übergeben werden kann.
3. Implementiere zuerst einen benannten Mehrhost-Ablauf mit Hash-/Versionsprüfung statt alle nativen Abhängigkeiten blind crosszukompilieren.
4. Erzeuge überprüfbare Buildreports und hole Artefakte zurück, ohne Zugangsdaten ins Projekt einzubetten.
5. Prüfe das Ergebnis tatsächlich auf der Zielplattform und dokumentiere lokale Hostexports sowie den neuen Workerpfad getrennt.

**Abnahme:**

- [ ] Mindestens ein konkret definierter Export auf ein anderes Desktop-OS ist reproduzierbar auslösbar und auf dem Ziel geprüft.
- [ ] Nicht verfügbare Zielworker oder SDKs ergeben klare nicht-unterstützt/blockiert-Meldungen.
- [ ] Das System behauptet keine universelle Crosscompilation oder Bereitstellung zusätzlicher Remoteinfrastruktur.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Project/PlatformPackages.cpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Building-and-Shipping.md)

<a id="task-wld-005"></a>

### WLD-005 – Floating Origin konsistent über alle benötigten Subsysteme umsetzen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** vorgeschlagen

**Abhängigkeiten:** WLD-002 (erledigt; siehe [Chunk streaming](Documentation/Engine-Core/Navigation-and-Worlds.md)), WLD-004 (erledigt; siehe Vertragsdokumentation)

**Voraussetzungen:** Eine gemeinsame Referenzszene für Physik, Rendering, Streaming, Scripting und Paketkomponenten.

**Ausgangslage:** Dieser große Ausbau ist nur erforderlich, wenn WLD-004 eine entsprechende Reichweitenanforderung und Lösung ergeben hat.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Scene/Scene.hpp`
- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke-PackageRegistry:packages/Funke.Networking/Source/Internal/NetworkObjects.cs`

**Anweisungen:**

1. Implementiere den beschlossenen Welt-/Lokalkoordinatenvertrag ohne stille Vermischung der beiden Räume.
2. Führe Originwechsel an einer definierten Framegrenze aus und aktualisiere Render-, Physik-, Audio-, Partikel-, Navigations- und Interpolationszustände.
3. Definiere das Verhalten von Caches, Bounds, Jobs und offenen asynchronen Ergebnissen über einen Shift hinweg.
4. Speichere Weltpositionen ohne Informationsverlust und halte Netzwerksnapshots in einem eindeutig versionierten Koordinatenraum.
5. Teste häufige Shifts während Bewegung, Kollisionen, Szenenstreaming, Save/Load und Multiplayer.
6. Dokumentiere Einschränkungen für Pakete und Drittanbieterkomponenten, die nicht am Shiftvertrag teilnehmen.

**Abnahme:**

- [ ] Ein Shift erzeugt keine künstliche Geschwindigkeit oder sichtbaren Sprung im geprüften Szenario.
- [ ] Save/Load und Netzwerkpartner rekonstruieren dieselbe Weltposition.
- [ ] Die bestätigten Reichweitenfälle aus WLD-004 bestehen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/Scenes.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp)
