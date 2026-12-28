# Funke – offene Aufgaben nach Komplexität

Stand 23. Dezember 2026. **30 offene Aufgaben.** Erledigte Aufgaben stehen nur in der Git-Historie, letzter vollständiger Stand: `e51f41b7`. Bewertet wird die verbleibende Arbeit einschließlich ihrer Abnahme. Innerhalb jeder Stufe sind die IDs aufsteigend sortiert. P0–P3 geben die Dringlichkeit an. Abhängigkeiten und benötigte Geräte stehen beim Auftrag.

| Komplexität | Maßstab |
| --- | --- |
| K1 · Gering | Eine vorhandene Funktion oder einen vorbereiteten Prüfpfad mit klarem Sollwert abnehmen. |
| K2 · Mittel | Eine abgegrenzte Änderung oder einen durchgängigen Ablauf mit überschaubaren Schnittstellen und Fehlerfällen prüfen. |
| K3 · Hoch | Mehrere Systeme, Artefakte oder Zielumgebungen integrieren oder Messungen mit kontrollierten Vergleichsbedingungen auswerten. |
| K4 · Sehr hoch | Einen neuen systemübergreifenden Vertrag entwerfen, etwa für ABI, Nebenläufigkeit, Rendering, Netzwerkzustand oder Datenmigration, und seine Wechselwirkungen absichern. |

## Aufgabenübersicht

### K2 · Mittel (10 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [EDT-030](#task-edt-030) | Game UI und Text | Font-Fallbacks auf weiteren Zielplattformen im Editor und Export prüfen |
| [EDT-045](#task-edt-045) | Scripting | iOS-Exporte ohne C# vom Mono-Runtime befreien |
| [EDT-065](#task-edt-065) | Game UI und Text | Funke.UI: Schriften mit hohen Großbuchstaben nicht mehr oben abschneiden |
| [PERF-17](#task-perf-17) | Performance | Physikzugriff auf abgeschaltete `Rigidbody3D` nicht mehr mit vollem Weltabgleich beantworten |
| [QAL-030](#task-qal-030) | Dokumentation | Unabhängigen Nutzungsbericht für die geprüften Referenzprojekte einholen |
| [QAL-031](#task-qal-031) | Auslieferung | Vorbereitete Desktop-Beta veröffentlichen und den echten Downloadweg prüfen |
| [QAL-036](#task-qal-036) | Auslieferung | Export aus dem installierten SDK mit nativen Engine-Paketen wie Funke.UI reparieren |
| [QAL-037](#task-qal-037) | Auslieferung | Export abbrechen, wenn Player und Engine-DLL aus verschiedenen Quellständen stammen |
| [QAL-038](#task-qal-038) | CI und Tests | Testläufe mit fehlendem oder ungültigem Inputscript sofort mit Fehler beenden |
| [QAL-039](#task-qal-039) | CI und Tests | Absturzbericht beim Beenden des Players von außen klären |

### K3 · Hoch (17 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [EDT-010](#task-edt-010) | Scripting | Nativen SDK-, Inspector- und Exportablauf auf sauberer Installation abnehmen |
| [EDT-041](#task-edt-041) | Editor | Drag-and-drop von Assets zu externen Anwendungen auf Linux und macOS ergänzen |
| [GFX-013](#task-gfx-013) | Beleuchtung 2D | Lichtmasken und selbstleuchtende Ausschlüsse für 2D einführen |
| [INP-007](#task-inp-007) | Input | Stabile Controllerzuordnung und Join-on-Press ergänzen |
| [INP-009](#task-inp-009) | Input | Visuellen Action-Map-Editor mit Rebindingvorschau bauen |
| [MEM-003](#task-mem-003) | Architektur und Speicher | Speicherdiagnostik auf Linux und macOS als verifizierten Weg anbieten |
| [PERF-16](#task-perf-16) | Performance | Regressionsschwellen auf kontrollierter CPU-/GPU-Hardware kalibrieren |
| [PM-24](#task-pm-24) | Physik | Physikmodulvarianten auf Geräten und im Release-SDK abnehmen |
| [QAL-008](#task-qal-008) | Plattformen | Desktop-Unterstützung mit einer reproduzierbaren Laufzeitmatrix belegen |
| [QAL-009](#task-qal-009) | Auslieferung | Installierte Editor-/SDK-/Playerabläufe ohne Source-Checkout prüfen |
| [QAL-012](#task-qal-012) | Auslieferung | Vorhandene Release-Signiergates tatsächlich verifizieren |
| [QAL-013](#task-qal-013) | Plattformen | Notarisierung exportierter macOS-Spiele als optionalen Ablauf ergänzen |
| [QAL-016](#task-qal-016) | Plattformen | iOS-Export auf einem physischen Gerät beweisen |
| [QAL-017](#task-qal-017) | Plattformen | iOS-Simulator als getrenntes, tatsächlich baubares Exportziel ergänzen |
| [QAL-021](#task-qal-021) | Plattformen | Mono-Interpretergrenzen mit Messungen und Kompatibilitätstests quantifizieren |
| [QAL-028](#task-qal-028) | Pakete | Paketupdate-Rollback und verbleibende Plattformpfade abnehmen |
| [QAL-029](#task-qal-029) | Pakete | Lizenzinventare der tatsächlichen Artefakte und unklare Beispielprojektlizenzen klären |

### K4 · Sehr hoch (3 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [GFX-018](#task-gfx-018) | Rendering 3D | FBX-Import über klar begrenzten, lizenzierten Importpfad ergänzen |
| [NET-012](#task-net-012) | Networking | NAT-Punchthrough mit definiertem Fallback prüfen und integrieren |
| [QAL-015](#task-qal-015) | Plattformen | Android-ABI-Grenzen explizit machen und zusätzliche Architektur gezielt ausbauen |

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
- [ ] Ein Projekt ohne C# und das Bolt-only-Fixture für iOS bauen, auf einem iPhone starten und App-Größe sowie Speicher mit und ohne C# sowie ganz ohne Script-Host (aus EDT-046) in die Dokumentation eintragen. Dabei auch ein Projekt mit C# bauen, um zu bestätigen, dass dieser Weg unverändert läuft.
- [x] Den Satz „iOS exports still link Mono“ ersetzt (Engine-Modules.md, Platform-Packages.md, Changelog, Skill `funke-build-and-ship`); dort steht jetzt, dass der iOS-Weg noch nicht auf Mac und iPhone geprüft ist. Diesen Zusatz nach der Geräteprüfung durch die Messwerte ersetzen.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.iOS/Builder/build.py`
- `Funke:platforms/Funke.Platform.iOS/Native/CMakeLists.txt`
- `Funke:platforms/Funke.Platform.iOS/Native/iOSMain.mm`
- `Funke:platforms/Funke.Platform.Android/Builder/build.py`
- `Funke:scripts/platform/funke_platform_sdk/protocol.py`
- `Funke:Github-Docs/Documentation/Engine-Core/Engine-Modules.md`

<a id="task-edt-065"></a>

### EDT-065 – Funke.UI: Schriften mit hohen Großbuchstaben nicht mehr oben abschneiden

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Hot Parcel gefunden (Stand `b311cd34` mit lokalen Änderungen, 23.12.2026).

**Ausgangslage:** Ein `Text` mit `Overflow = Clip`, dessen Höhe der Schriftgröße entspricht, verliert mit `PressStart2P.ttf` die oberste Pixelzeile, obwohl darunter Platz frei bleibt. Ursache: `PackageEntry.cpp` setzt die Grundlinie fest auf Mitte + 0,35 × Schriftgröße und liest die Maße der Schrift nicht. Das passt zu Großbuchstaben von etwa 0,7 em. Press Start 2P hat 1,0 em Oberlänge und keine Unterlänge und ragt deshalb 0,15 em über die Box. `Document.cpp` rechnet bei Rich Text ebenfalls mit festen Werten (Grundlinie 1,0 em, Unterlänge 0,3 em); dort wurde kein Fehler beobachtet.

**Umgehung im Spiel:** Box 1,5 × Schriftgröße hoch und um 0,09 × Schriftgröße nach oben versetzt (`PixelView.cs`).

**Dateien und Einstiegspunkte:**

- `Funke:packages/Funke.UI/src/PackageEntry.cpp` (`fontSize * .35f`, zwei Stellen: Textbild und normaler Text)
- `Funke:packages/Funke.UI/src/Document.cpp` (`line.Base`, `line.Height`)

**Anweisungen:**

1. Einen kleinen Fall mit Press Start 2P und der Standardschrift anlegen, Box genau so hoch wie die Schriftgröße.
2. Die Grundlinie aus den Maßen der Schrift bestimmen. Die Lage der Standardschrift darf sich dabei nicht ändern, sonst verschieben sich Editor, Launcher und bestehende Spiele.
3. Auswahl, Caret, Unterstreichung, Links und Schrift-Fallbacks mitprüfen, weil sie dieselben festen Werte verwenden.

**Abnahme:**

- [ ] Press Start 2P ist in einer Box von 1,0 × Schriftgröße vollständig sichtbar.
- [ ] Bildvergleich: Editor und Launcher bleiben mit der Standardschrift pixelgleich.

<a id="task-perf-17"></a>

### PERF-17 – Physikzugriff auf abgeschaltete Rigidbody3D nicht mehr mit vollem Weltabgleich beantworten

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** bestätigt (Messung und Code)

**Befund (25.12.2026, Dist-Player):** Liest oder setzt ein Script einen Laufzeitwert wie `LinearVelocity` an einem `Rigidbody3D`, dessen Entity abgeschaltet ist, gibt es keinen Körper. `PhysicsWorld3D::EnsureBody` ruft dann `Impl::Sync(scene, 0.0f)` für die ganze Welt auf, findet danach wieder keinen Körper und liefert 0. Das wiederholt sich bei jedem Zugriff, ohne Warnung. Bei elf geladenen Szenenteilen und einigen Dutzend abgeschalteten Autos lagen 66 % der Samples des Hauptthreads in diesem Weg.

| Fall | vorher | Script fragt abgeschaltete Autos nicht mehr |
| --- | --- | --- |
| Flug über die Stadt | 14,1 ms im Mittel, p99 17,8 ms | 6,95 ms (Bildwiederholrate), p99 8,9 ms |
| Polizeieinsatz mit fünf Sternen | 10,0 bis 10,7 ms | 6,96 ms |

**Aufgabe und Abnahme:**

- [ ] Ohne Abgleich antworten, wenn die Entity in der Hierarchie abgeschaltet ist. Sonst höchstens einmal abgleichen, solange sich an der Szene nichts geändert hat.
- [ ] Setzen und Kräfte an abgeschalteten Körpern: Verhalten festlegen und dokumentieren (heute gehen sie stumm verloren), im Development-Build einmal je Entity warnen.
- [ ] Test: 1.000 Zugriffe auf einen abgeschalteten Körper lösen keinen Abgleich aus (`PhysicsSyncStats3D`); ein im selben Frame erzeugter oder eingeschalteter Körper liefert weiterhin sofort seine Werte.
- [ ] Den gleichen Weg bei 2D-Körpern und `CharacterController3D` prüfen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp` (`EnsureBody`)
- `Funke:Funke-Engine/src/Scripting/ScriptBindingsPhysics3D.cpp` (`ResolveBody`)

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

**Stand 23.12.2026:** Der Inhaber hält die Veröffentlichung weiter zurück. Eine neue Beta soll aus einem Commit mit vollständig grüner CI entstehen.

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

<a id="task-qal-036"></a>

### QAL-036 – Export aus dem installierten SDK mit nativen Engine-Paketen wie Funke.UI reparieren

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Hot Parcel gefunden (Stand `b311cd34` mit lokalen Änderungen, 23.12.2026).

**Ausgangslage:** Ein Projekt mit Funke.UI lässt sich mit dem gepackten SDK (`bin/Dist-windows-x86_64/Funke-Launcher`, außerhalb des Repositorys) nicht exportieren. Der Build endet mit `Required Pkg.Funke.UI.Native.dll not found at Pkg.Funke.UI.Native.dll` und `Required artifact staging failed`, mit Development- und mit Release-Profil. Der Editor nutzt denselben Code, wurde aber nicht eigens geprüft. Aus dem Source-Checkout tritt der Fehler nicht auf.

**Ursache:** `GameBuilder.cpp` sucht native Engine-Pakete neben dem Runtime-Ordner, im SDK also unter `EngineSDK/Pkg.<Name>.Native`. `CopyEngineSdk.py` legt sie unter `EngineSDK/bin/<Konfiguration>/Pkg.<Name>.Native` ab. Auch der Paketbau des Projekts unter `.funke/build/packages/bin/<Konfiguration>/` wird nicht durchsucht, weil dieser Pfad nur für Pakete gilt, die keine Engine-Pakete sind. Nach dem Kopieren des Paketordners direkt nach `EngineSDK/` lief der Export durch, und das Spiel startete ohne Fehler im Log.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp` (`candidateDirectories` beim Kopieren der nativen Pakete)
- `Funke:scripts/CopyEngineSdk.py`
- `Funke:scripts/ci/standalone_sdk_test.py`

**Anweisungen:**

1. Den Paketordner des SDK und den Paketbau des Projekts als weitere Kandidaten aufnehmen. Die Prüfung des Engine-Hashs bleibt und entscheidet, welches Paket passt.
2. Den Standalone-Test um ein Engine-Paket mit nativer Schicht (Funke.UI) erweitern. Bisher prüft er nur Pakete mit C#-Schicht.

**Abnahme:**

- [ ] Ein Projekt mit Funke.UI wird mit einem SDK außerhalb des Repositorys als Development und als Release exportiert.
- [ ] Beide Exporte starten, und `PackageHost` meldet das geladene Paket.
- [ ] Der Standalone-Test schlägt ohne die Korrektur fehl.

<a id="task-qal-037"></a>

### QAL-037 – Export abbrechen, wenn Player und Engine-DLL aus verschiedenen Quellständen stammen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Hot Parcel gefunden (Stand `b311cd34` mit lokalen Änderungen, 23.12.2026).

**Ausgangslage:** Ein Export aus dem Source-Checkout baut Engine, Player und Pakete nacheinander. Ändern sich währenddessen Engine-Header, etwa durch eine andere Sitzung, stammen `Funke-Engine.dll` und die Spieldatei aus verschiedenen Ständen. `funke build` meldete trotzdem `Build complete` mit Exitcode 0. Erst das gestartete Spiel schrieb `HotParcel.exe was compiled against other engine headers (864b0531c73fdc03) than the loaded Funke-Engine.dll (081747a15b41d0c8)`; dazu kam ein WebGPU-Validierungsfehler.

**Ursache:** `GameBuilder.cpp` vergleicht nur native Pakete mit dem Hash der Engine. Der Header-Schlüssel des Players (`EngineAbi.hpp`) wird erst beim Spielstart geprüft und dort nur gemeldet.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp`
- `Funke:Funke-Engine/src/Core/EngineAbi.hpp`
- `Funke:scripts/generate_build_metadata.py`

**Anweisungen:**

1. Den Header-Schlüssel von Player und Engine-DLL vor dem Abschluss des Exports vergleichen, ohne das Spiel zu starten.
2. Bei Abweichung einmal neu bauen. Bleibt sie bestehen, mit einer klaren Meldung und Exitcode ungleich 0 abbrechen.

**Abnahme:**

- [ ] Ein Export mit absichtlich veraltetem Player schlägt fehl und nennt beide Schlüssel.
- [ ] Ein normaler Export läuft unverändert durch.

<a id="task-qal-038"></a>

### QAL-038 – Testläufe mit fehlendem oder ungültigem Inputscript sofort mit Fehler beenden

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Hot Parcel gefunden (Stand `b311cd34` mit lokalen Änderungen, 23.12.2026).

**Ausgangslage:** Zeigt `--input-script` auf eine fehlende Datei, schreibt der Player `Input script not found` ins Log und läuft danach unbegrenzt weiter. Ein Schreibfehler im Dateinamen blockiert so einen automatischen Lauf bis zu dessen Zeitlimit und sieht wie ein Hänger aus. Reproduziert mit `Funke-Runtime.exe --background --mute --input-script=<fehlende Datei>`: Der Prozess lief nach 14 Sekunden noch. Ein nicht lesbares Script nimmt im Code denselben Weg. `funke run` prüft die Datei ebenfalls nicht.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/DevTools/RunAutomation.cpp` (`Input script not found`)
- `Funke:Funke-CLI/src/Commands/ProjectCommands.cpp` (Weitergabe von `input-script`)
- `Funke:Github-Docs/Documentation/Editor/Testing.md`

**Anweisungen:**

1. Den Lauf bei fehlendem oder ungültigem Script mit Exitcode ungleich 0 beenden, bevor die Szene startet.
2. In `funke run` die Datei prüfen, bevor Pakete und Scripts gebaut werden.

**Abnahme:**

- [ ] Fehlende Datei und ungültiges JSON beenden Player und `funke run` jeweils mit Fehlertext und Exitcode ungleich 0.
- [ ] Gültige Scripts laufen unverändert.

<a id="task-qal-039"></a>

### QAL-039 – Absturzbericht beim Beenden des Players von außen klären

**Komplexität:** K2 · **Status:** offen · **Priorität:** P3 · **Art:** Prüfauftrag · **Belegstatus:** Verhalten bestätigt, Ursache offen

**Herkunft:** Beim Bau des Spiels Hot Parcel gefunden (Stand `b311cd34` mit lokalen Änderungen, 23.12.2026).

**Ausgangslage:** Beendet Git Bash den laufenden Player mit `kill` oder `timeout`, schreibt der CrashReporter ein Minidump, obwohl das Spiel nicht abgestürzt ist. Zweimal beobachtet. Der ausgelesene Dump enthält den Code `0xE0000104` (`k_AbortCode`), es wurde also `abort()` aufgerufen. Ein Lauf mit `--quit-at=5s` endet mit Exitcode 0 und ohne Dump. Solche Dumps sammeln sich in `%LOCALAPPDATA%\Funke\CrashDumps` und lassen sich nicht von echten Abstürzen unterscheiden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Core/CrashReporter.cpp`

**Anweisungen:**

1. Mit den PDBs feststellen, wer `abort()` aufruft. Vermutung: Statische Objekte werden abgebaut, nachdem die übrigen Threads schon beendet sind.
2. Prüfen, ob derselbe Weg ohne Git Bash vorkommt, zum Beispiel beim Abmelden von Windows. Nur dann das Herunterfahren korrigieren.
3. Sonst das Verhalten in `Testing.md` festhalten. Echte `abort()`-Aufrufe müssen weiter einen Dump erzeugen.

**Abnahme:**

- [ ] Der Aufrufer von `abort()` ist benannt und das Ergebnis dokumentiert oder behoben.

## Aufträge mit Komplexität K3

<a id="task-edt-010"></a>

### EDT-010 – Nativen SDK-, Inspector- und Exportablauf auf sauberer Installation abnehmen

**Komplexität:** K3 · **Status:** teilweise erledigt; Restabnahme offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 23.12.2026:** Die CI-Tests des nativen Script-SDK bestanden unter Linux (`2b7e72d4`, [Lauf 51320165719](https://github.com/Ben-Scr/Funke/actions/runs/51320165719)) und macOS (`378febdc`, [Lauf 51305287727](https://github.com/Ben-Scr/Funke/actions/runs/51305287727)). **Blockiert:** saubere Zielsysteme sowie Inspector und PCH-Wechsel im macOS-Editor brauchen diese Rechner.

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

**Stand (10.12.2026):** macOS ist umgesetzt (`Funke-EditorCore/src/Gui/MacFileDrag.mm`, AppKit-Dragging-Session mit Datei-URLs, nur Kopieren, kein Drop zurück in den Editor). Der Editor baut und startet damit auf macOS 27.2.1 arm64; die Editor-Tests bestehen. Der Projektinhaber hat am selben Tag von Hand eine Datei aus dem Asset Browser gezogen; sie kam beim Empfänger an. Known Limitations nennt macOS deshalb nicht mehr als Grenze. Nicht einzeln protokolliert sind eine zweite Anwendung, Umlaute und Leerzeichen, mehrere Dateien und ein abgebrochener Drag (der Agentenlauf durfte keine Mauseingabe senden).

**Stand (23.12.2026):** Linux ist für X11 umgesetzt (`Funke-EditorCore/src/Gui/X11FileDrag.cpp`, XDND, `text/uri-list`, nur Kopieren). Geprüft unter Xvfb mit einem GTK- und einem SDL-Empfänger: Umlaute, Leerzeichen, `%20#`, mehrere Dateien, mehrere Drags nacheinander, Abbruch mit Escape über beiden, Ablegen im Editor. Wayland meldet sich im Log als nicht unterstützt. Offen: ein echter Linux-Dateimanager und die oben genannten macOS-Einzelfälle.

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

<a id="task-gfx-013"></a>

### GFX-013 – Lichtmasken und selbstleuchtende Ausschlüsse für 2D einführen

**Komplexität:** K3 · **Status:** abgenommen unter Windows, Android und Web; iOS und Paketrelease offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Stand 23.12.2026:** Der Masken-Showcase besteht als echter Export auf dem Pixel 9a (Android 17, Mali-G715) und in Chrome mit Hardware-WebGPU: Layer, Emission, halbtransparentes Glas und beide Zeichenreihenfolgen (Abweichung höchstens 0,9 von 255); die UI bleibt unverändert. Die Zusatzziele kosten auf dem Pixel bei 2424 × 1080 etwa 1,4 ms GPU-Arbeit je Frame, 60 FPS bleiben. Offen: iOS (Mac und iPhone nötig) und das Paketrelease von Funke.Lighting2D und Funke.Tilemap2D.

**Stand 14.12.2026:** 16 Lichtlayer (`Light2D.Layers`) und die neue Paketkomponente `LightReceiver2D` (Layer, Emission 0–1) für Sprites, Tilemaps, Terrain, Welttext, Partikel und 2D-Meshes. Die Engine trägt je Instanz einen 24-Bit-Surface-Tag und schreibt nur auf Anforderung eines Szeneneffekts (`WantsSurface`) zwei zusätzliche Ziele (Emission, Lichtgruppen); ohne abweichende Receiver entstehen keine Kosten. Der Lichtpass rechnet `(Farbe − Emission)·Beleuchtung + Emission`. Ambient und Occluder ignorieren Layer. Alte Szenen rendern pixelgleich (Vergleich alter/neuer Paketstand). Belege: Engine 1192, Editor 339, Paket-Harness 11/11, Showcase-Lauf mit Screenshotprüfung (überlappende Receiver, halbtransparentes Glas, gleiche Ergebnisse bei umgekehrter Zeichenreihenfolge, UI unverändert). Paket im Registry-Klon, uncommittet; `Funke.Tilemap2D` braucht jetzt die neue Engine-API, Versionssprung offen. Grenze: Welt-UI-Canvases schreiben keine Surface-Ziele.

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

- [x] Ein Licht beeinflusst ausschließlich die vorgesehenen Empfänger.
- [x] Emissive-/Unlit-Inhalte bleiben trotz dunklem Ambient sichtbar.
- [x] Keine Änderung allein aufgrund der Renderreihenfolge gleichartiger transparenter Empfänger.
- [ ] Dieselbe Prüfung auf iOS und Veröffentlichung der beiden Pakete.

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

**Komplexität:** K3 · **Status:** teilweise erledigt; Restarbeit offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Stand (23.12.2026):** `memory.report` nennt je Besitzer belegte und reservierte Bytes mit Quelle; nicht messbare Bereiche stehen als unbekannt mit Grund. Es gibt keinen globalen Allocator-Hook außerhalb von Windows-Debug. Allocate/Free und 50 Szenenwechsel sind auf Windows (Release, Debug) und Linux (Release) gemessen und dokumentiert. Offen ist nur macOS (dort weder gebaut noch gelaufen): `Funke-Engine-Tests -tc="*emory report*,*native heap*,*scene changes*"` und die Werte in den Speicher-Prüfstand eintragen.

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

<a id="task-prf-004"></a>
<a id="task-perf-16"></a>

### PERF-16 – Regressionsschwellen auf kontrollierter CPU-/GPU-Hardware kalibrieren

**Komplexität:** K3 · **Status:** Restabnahme offen · **Priorität:** P2

Hier ist die verbleibende Schwellenprüfung aus PRF-004 zusammengeführt. Der CI-Trend auf gemeinsam genutzter Hardware und die Erkennung eines künstlichen Rückschritts sind belegt. [Messvertrag](Documentation/Editor/Benchmark-Results.md) · [Prüfstand](Documentation/Editor/Performance-Remaining-2026-11.md#perf-15-and-perf-16-evidence-still-unavailable).

- [ ] Die Referenzfälle aus PRF-002 (erledigt) auf einem kontrollierten Runner wiederholen. Build, Workload, Treiber und Geräteklasse binden, Rohdaten und Streuung auswerten.
- [ ] Relative und absolute Schwellen sowie Mindeststichprobe mit einem kontrollierten Rückschritt und unveränderten Wiederholungen prüfen. Baseline- und Hardwarewechsel im CI-Artefakt mit Grund festhalten.

<a id="task-pm-24"></a>

### PM-24 – Physikmodulvarianten auf Geräten und im Release-SDK abnehmen

**Komplexität:** K3 · **Status:** teilweise erledigt (Release-SDK/Installer unter Windows, Desktop-CI, Android-Emulator und Pixel 9a); iOS blockiert · **Priorität:** P0

**Stand 23.12.2026:** `physics-on`, `physics-off` und der Basisfall `pass` bestanden auf einem echten Pixel 9a (Android 17, Mali-G715), Arbeitsbaum auf `2b7e72d4`. [Nachweis](Documentation/Engine-Core/Physics-Modules-Verification.md#physical-android-phone-on-23-december-2026). Offen ist nur noch iOS (Mac mit Xcode und iPhone nötig).

**Stand 22.12.2026:** [CI-Lauf 49819175446](https://github.com/Ben-Scr/Funke/actions/runs/49819175446) (16.12., `83f282d3`) baute neun Varianten unter Windows, baute und testete `v2-2d-3d` unter Linux und macOS und konfigurierte dort je neun CMake-Varianten. `android_smoke_lane.py` hat die Fälle `physics-on` und `physics-off`; beide liefen auf einem Android-15-Emulator (x86_64-Image, arm64-APK übersetzt), `physics-off` 4/4, `physics-on` 3/4 mit einem ungeklärten Prozessende ohne Absturzbericht. [Nachweis](Documentation/Engine-Core/Physics-Modules-Verification.md#desktop-ci-and-android-emulator-on-22-december-2026). **Blockiert:** iOS braucht einen Mac mit Xcode und ein iPhone.

**Stand 14.12.2026:** [Windows-SDK und Modulprüfungen](Documentation/Engine-Core/Physics-Modules-Verification.md#additional-sdk-and-module-checks-on-14-december-2026) auf dem Arbeitsbaum zu `bd62b08e`. ZIP und Setup bestanden den Fallback und die Ablehnung bei exakter Modulauswahl. Das Test-SDK ist wegen abweichender Build-Stempel nicht freigabefähig. Der native CMake-Katalog und die Varianten mit Sprach- und Textsuffixen sind korrigiert. Ein exakter 2D-Export ohne Physik und Scriptsprachen lief mit der deklarierten Dist-Variante. Unter WSL bestanden neun Premake- und neun CMake-Konfigurationen. Die C#-Browserfälle sind [seit dem 11.12. belegt](Documentation/Engine-Core/Physics-Modules-Verification.md#c-physics-calls-in-the-browser-on-11-december-2026).

- [x] Lokal auf macOS 27.2.1 arm64 bestanden am 10.12.2026 `physics_cmake_matrix.py` und `physics_module_matrix.py --build --variant v2-2d-3d` auf `f3490aac` mit den macOS-Buildkorrekturen dieses Tages. Linux und macOS bestanden am 16.12.2026 in CI (`83f282d3`).
- [ ] Die Linux-/macOS-CI-Artefakte für Rendering-only und Vollbuild mit dem vorgesehenen Integrationsstand abgleichen. Die entsprechenden Jobs am veröffentlichten Stand bestanden. [CI-Nachweis für 67e570bf](Documentation/Editor/Testing.md#verified-desktop-ci-run)
- [x] Android-APKs mit und ohne Physik auf Gerät oder Emulator starten. (22.12.2026 Emulator, 23.12.2026 Pixel 9a)
- [ ] Varianten mit und ohne Physik auf iOS bauen und ausführen.

[Modulverträge](Documentation/Engine-Core/Engine-Modules.md) · [Prüfbericht und Vergleichsgrenzen](Documentation/Engine-Core/Physics-Modules-Verification.md).

<a id="task-qal-008"></a>

### QAL-008 – Desktop-Unterstützung mit einer reproduzierbaren Laufzeitmatrix belegen

**Komplexität:** K3 · **Status:** teilweise erledigt (Windows-Zeile); Restarbeit offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 23.12.2026:** Der erweiterte Exporttest (fehlendes Grafikbackend, fehlender ScriptCore, fehlende Spielassembly) bestand in den CI-Jobs für Linux und macOS ([Nachweis](Documentation/Editor/Desktop-Runtime-Matrix-2026-12.md#ci-regression-test)). **Blockiert:** Die Linux-Zeile braucht ein echtes Linux-System mit GPU; WSL zählt nicht.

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

**Stand 23.12.2026:** Der Linux-Installer bestand auf einem frischen CI-Runner Installation, Editor, Export, Upgrade und Deinstallation; Nutzerprojekte blieben erhalten ([Nachweis](Documentation/Editor/Standalone-Verification.md#linux-installer-in-ci-on-23-december-2026)). CI-Lauf 51370860322 (`c6894a79`) bestand Windows, Windows-Standalone, Linux und den Web-Export-Smoke; der macOS-Job bekam von GitHub keinen Runner. Behoben: Der Testaufbau trug temporäre Ordner in den Benutzer-`PATH` des Testrechners ein. **Blockiert:** Windows Sandbox ist auf dem Entwicklungsrechner nicht aktiviert; ein sauberes Windows-System fehlt.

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
- [ ] Das gebaute Windows-Setup installiert mit und ohne die Komponente „C# scripting“ (aus EDT-047). Öffnen und Export ohne C# sind seit dem 23.12.2026 mit dem aufgeteilten Payload geprüft; das Setup selbst wurde lokal nicht kompiliert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Standalone-Verification.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/scripts/ci/standalone_sdk_test.py) · [Beleg 3](https://github.com/Ben-Scr/Funke/actions/runs/41534529365/job/125630786622)

<a id="task-qal-012"></a>

### QAL-012 – Vorhandene Release-Signiergates tatsächlich verifizieren

**Komplexität:** K3 · **Status:** teilweise erledigt; echte Signaturen blockiert · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 23.12.2026:** Weiter blockiert. Im Repository sind weder Signier-Secrets noch `FUNKE_SIGNING_PUBLISHER` hinterlegt. Die lokalen Release-Tests (46) bestehen.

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

**Stand 23.12.2026:** Blockiert. Mac, Xcode, Provisioning und iPhone fehlen.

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

<a id="task-qal-021"></a>

### QAL-021 – Mono-Interpretergrenzen mit Messungen und Kompatibilitätstests quantifizieren

**Komplexität:** K3 · **Status:** teilweise erledigt (Desktop, Android und Web gemessen); iOS und weitere Browser offen · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 14.12.2026:** Fixture `Tests/MonoBench` und Lane `scripts/dev/MonoBench.ps1` (`mono_bench_lane.py`, 4 Tests). 10 frische Läufe je Ziel, abwechselnd, auf Ryzen 9 7900X / RX 7800 XT: Desktop-CoreCLR (Dist, .NET 10.0.14) gegen Web-Mono-Interpreter in Headless-Chrome 158. Web/Desktop: Rechnen und Engine-Aufrufe etwa 5×, Allokation 17×, System.Text.Json 28× langsamer; ein Update mit Transform-Zugriff kostet auf Web etwa 1,1 µs je Entity (Desktop 0,27 µs). Kulturprüfungen mit festen Sollwerten bestanden auf beiden Zielen in allen 20 Läufen; auf Web ergibt `double.TryParse("1,5")` 15, benannte Kulturen werfen. Web-AOT baut nach Rooting, stürzt aber in `ScriptEngine::LoadCoreAssembly` ab; nichts ausgeliefert. Rohdaten unter `Tests/MonoBench/results/`, Bericht [Mono-Interpreter-Messungen](Documentation/Scripting/Mono-Interpreter-Measurements-2026-12.md).

**Stand 23.12.2026:** Zweiter Lauf mit sechs frischen Läufen je Ziel auf Desktop, Pixel 9a (AOT und JIT) und Web (getrimmt und ungetrimmt). Pixel 9a gegen Desktop: Rechnen und Engine-Aufrufe 3,5×, Allokation und JSON etwa 10×; AOT verkürzt den Start, nicht den Frame. Alle 26 Sollwertprüfungen bestanden in allen 30 Läufen. Die Lane installiert auf Android und setzt mit `-Resume` fort. Offen: iOS (Mac und iPhone nötig), Edge, Firefox, Safari und Browser auf Telefonen.

**Abhängigkeiten:** [QAL-016](#task-qal-016), QAL-018 (erledigt)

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

**Stand 23.12.2026:** Der macOS-CI-Job führt `package_update_rollback_test.py` jetzt nach dem Installer-Upload aus (Artefakt `Funke-Package-Rollback-macOS`). Er lief noch nicht; der Schritt braucht einen Push. Danach bleibt nur ein echter entfernter SMB-Server.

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

**Komplexität:** K3 · **Status:** teilweise erledigt; Restentscheidungen offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** bestätigt

**Stand 23.12.2026:** Der Inhaber hat drei Punkte entschieden; sie sind [umgesetzt](Documentation/Editor/License-Inventory-2026-12.md#owner-decisions-of-23-december-2026): beide .NET-Lizenztexte in Exporten, MIT-Text in den fünf Setup-Paketen (noch nicht veröffentlicht), neutrale Plattformsymbole.

**Stand 14.12.2026:** [Lizenzinventar](Documentation/Editor/License-Inventory-2026-12.md#follow-up-of-14-december-2026) und [SDK-Prüfung](Documentation/Editor/License-Inventory-2026-12.md#sdk-notice-verification-on-14-december-2026). Die Unicode-Lizenz ist in SDK, ZIP, Installer-Payload, beiden Runtimes und einem Windows-Export belegt. Der Validator verlangt sämtliche fest hinterlegten Lizenztexte. Premake und die mitgelieferten Bibliotheken wurden für Windows und Linux geprüft. Die Dokumentation verzeichnet den Austausch der Standardtexturen und den Herkunftsnachweis für Noto Sans CJK.

**Prüfstand (7.12.2026):** Das [Lizenzinventar](Documentation/Editor/License-Inventory-2026-12.md) erfasst die beta.1-Artefakte zu `67e570bf`: Windows-Editor-ZIP und macOS-Archiv entpackt, Linux-`.run` und macOS-`.dmg` über ihre Manifeste. Den Windows-Setup konnte 7-Zip nicht öffnen. Es enthält 25 Komponenten mit Versionen und Pins, dazu die Datei-Hashes der Lizenztexte als [JSON](Documentation/Editor/Evidence/license-inventory-beta1-67e570bf.json). In `THIRD_PARTY_LICENSES.md` wurden belegte Lücken korrigiert: das LZ4-Copyright, die Dateinamen für Linux und macOS, Premake (ausgeliefert, bisher nicht aufgeführt) und die Angabe zu den Dawn-Drittanbieterlizenzen.

**Offene Entscheidungen und Restarbeit:**

- [x] Die offenen .NET-Lizenzentscheidungen für gebündelte Laufzeiten klären und die tatsächlich exportierten Texte gegen das jeweilige Runtime-Pack prüfen. (23.12.2026, Windows)
- [x] Die Premake-Nachweise um die macOS-Binärdatei ergänzen ([Prüfung vom 22.12.2026](Documentation/Editor/License-Inventory-2026-12.md#macos-premake-check-on-22-december-2026)).
- [ ] Die Lizenztexte der nächsten Release-Artefakte abgleichen.
- [ ] Weitergabebedingungen der mitgelieferten .NET-SDK- und VC++-Installer sowie die Lizenz von Inno Setup prüfen; für die fünf mitgelieferten Pakete neue Releases mit dem ergänzten Lizenztext veröffentlichen.
- [x] Herkunft und Nutzungsbedingungen der Plattformsymbole dokumentieren. (23.12.2026: durch eigene ersetzt)
- [ ] Das externe Archiv `89580300…` (Version 1.0.1) steht in der Asset Library weiterhin auf NOASSERTION und lässt sich importieren. Bis der Rechteinhaber eine Lizenz dokumentiert, bleibt das Paket ungeklärt und von jeder Freigabe ausgenommen.

**Voraussetzungen:** Fehlende Rechte-/Lizenzentscheidungen des jeweiligen Rechteinhabers blockieren eine öffentliche Weiterverteilung; der Agent darf keine fremde Lizenz erfinden. Prüfung des fertigen Artefakts benötigt dessen Build.

**Ausgangslage:** MIT-Lizenz und Third-Party-/Fontinventare sind vorhanden. Root fand im Asset-Library-Katalog den Eintrag für das Archiv `89580300…` mit NOASSERTION; das ist eine ungeklärte Lizenzangabe, kein Nachweis unerlaubter Inhalte. Finale Binärinventare wurden nicht vollständig rechtlich geprüft.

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

<a id="task-net-012"></a>

### NET-012 – NAT-Punchthrough mit definiertem Fallback prüfen und integrieren

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** NET-011 (erledigt, siehe Abschnitt Relay in der README von Funke.Networking). Der Relayserver kann als Rendezvous dienen; er kennt beide Außenadressen und prüft Tickets.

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

**Komplexität:** K4 · **Status:** teilweise erledigt; Restarbeit offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Stand (23.12.2026):** Die [Architekturmatrix](Documentation/Editor/Platform-Packages.md#architectures) ist festgelegt. Nicht unterstützte ABIs scheitern vor dem Build mit Grund; vor dem Packen prüft der Builder den ELF-Header jeder nativen Bibliothek und die ABIs der AARs. arm64 bleibt die einzige unterstützte ABI. Offen: `x86_64` bauen und auf einem x86_64-Emulator ausführen; dessen Systemabbild muss erst heruntergeladen werden.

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

