# Funke – offene Aufgaben nach Komplexität

Stand 27. Dezember 2026. **72 offene Aufgaben.** Erledigte Aufgaben stehen nur in der Git-Historie, letzter vollständiger Stand: `e51f41b7`. Bewertet wird die verbleibende Arbeit einschließlich ihrer Abnahme. Innerhalb jeder Stufe sind die IDs aufsteigend sortiert. P0–P3 geben die Dringlichkeit an. Abhängigkeiten und benötigte Geräte stehen beim Auftrag.

| Komplexität | Maßstab |
| --- | --- |
| K1 · Gering | Eine vorhandene Funktion oder einen vorbereiteten Prüfpfad mit klarem Sollwert abnehmen. |
| K2 · Mittel | Eine abgegrenzte Änderung oder einen durchgängigen Ablauf mit überschaubaren Schnittstellen und Fehlerfällen prüfen. |
| K3 · Hoch | Mehrere Systeme, Artefakte oder Zielumgebungen integrieren oder Messungen mit kontrollierten Vergleichsbedingungen auswerten. |
| K4 · Sehr hoch | Einen neuen systemübergreifenden Vertrag entwerfen, etwa für ABI, Nebenläufigkeit, Rendering, Netzwerkzustand oder Datenmigration, und seine Wechselwirkungen absichern. |

## Aufgabenübersicht

### K1 · Gering (3 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [EDT-066](#task-edt-066) | Game UI und Text | Überflüssige CJK-Warnung im Player und Dezimalkomma im Fehlerlog beseitigen |
| [QAL-046](#task-qal-046) | CI und Tests | Screenshots aus Inputscripts immer als PNG benennen |
| [QAL-052](#task-qal-052) | Auslieferung | Splash zeigt in Release-Exporten „Development“ |

### K2 · Mittel (32 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [EDT-030](#task-edt-030) | Game UI und Text | Font-Fallbacks auf weiteren Zielplattformen im Editor und Export prüfen |
| [EDT-045](#task-edt-045) | Scripting | iOS-Exporte ohne C# vom Mono-Runtime befreien |
| [EDT-065](#task-edt-065) | Game UI und Text | Funke.UI: Schriften mit hohen Großbuchstaben nicht mehr oben abschneiden |
| [EDT-067](#task-edt-067) | Game UI und Text | Funke.UI: bei einem abgelehnten Widget-Baum Widget und Feld nennen |
| [EDT-068](#task-edt-068) | Assets und Szenen | Ungültige Werte in project.json melden, statt sie still zu ersetzen |
| [EDT-069](#task-edt-069) | Scripting | LoadScene aus OnUpdate: sofortiges Entladen des aufrufenden Scripts klären |
| [EDT-070](#task-edt-070) | Assets und Szenen | Fehlende Modell- und Materialverweise in Szenen melden |
| [EDT-071](#task-edt-071) | Game UI und Text | Funke.UI: Skalierung einer Pose auf Text und Kinder anwenden |
| [EDT-072](#task-edt-072) | Scripting | Entity.Create mit Position in 3D-Projekten nicht mehr an den Ursprung setzen |
| [EDT-073](#task-edt-073) | Scripting | Szenenneustart: Klick-Handler der entladenen Skripte von den UI-Komponenten lösen |
| [INP-012](#task-inp-012) | Input | Web: unsichtbaren Mauszeiger nicht in jedem Frame neu beim Browser anfordern |
| [PERF-17](#task-perf-17) | Performance | Physikzugriff auf abgeschaltete Körper im Dist-Player nachmessen |
| [PERF-18](#task-perf-18) | CLI | Dateisuche bei `funke validate` unter Linux und macOS nachmessen |
| [PERF-19](#task-perf-19) | Editor | „Add Component“ nach Skript-Reload und bis zur ersten Anzeige prüfen |
| [PERF-21](#task-perf-21) | Launcher | Blockade beim Löschen großer Projektkopien prüfen |
| [PERF-22](#task-perf-22) | Audio | Szenenwechsel mit gehaltenen Clips und Texturen nachmessen |
| [PERF-23](#task-perf-23) | Asset-Registry | Dateizugriffe beim Laden defekter Szenen prüfen |
| [PERF-41](#task-perf-41) | Performance | Funke.UI: bewegte Pfade ohne neue Textur in jedem Frame zeichnen |
| [PM-27](#task-pm-27) | Physik | Physikabfragen vor dem ersten festen Schritt einer Szene beantworten |
| [QAL-030](#task-qal-030) | Dokumentation | Unabhängigen Nutzungsbericht für die geprüften Referenzprojekte einholen |
| [QAL-031](#task-qal-031) | Auslieferung | Vorbereitete Desktop-Beta veröffentlichen und den echten Downloadweg prüfen |
| [QAL-036](#task-qal-036) | Auslieferung | Export aus dem installierten SDK mit nativen Engine-Paketen wie Funke.UI reparieren |
| [QAL-037](#task-qal-037) | Auslieferung | Export abbrechen, wenn Player und Engine-DLL aus verschiedenen Quellständen stammen |
| [QAL-038](#task-qal-038) | CI und Tests | Testläufe mit fehlendem oder ungültigem Inputscript sofort mit Fehler beenden |
| [QAL-039](#task-qal-039) | CI und Tests | Absturzbericht beim Beenden des Players von außen klären |
| [QAL-040](#task-qal-040) | Auslieferung | Lokale Pfade und Windows-Benutzernamen aus exportierten Spielen entfernen |
| [QAL-041](#task-qal-041) | Auslieferung | Liegengebliebene Zwischenordner abgebrochener Exporte aufräumen |
| [QAL-042](#task-qal-042) | Auslieferung | Veraltete Objektdateien nach abgebrochenem oder überlapptem Dist-Build erkennen |
| [QAL-043](#task-qal-043) | Plattformen | Web: PlayerPrefs beim Verlassen der Seite speichern |
| [QAL-044](#task-qal-044) | Plattformen | Gleichzeitige Web-Exporte im gemeinsamen Cache gegeneinander absichern |
| [QAL-045](#task-qal-045) | CI und Tests | Run.ps1: Paketabhängigkeiten auch mit dem privaten Player-Abbild auflösen |
| [QAL-047](#task-qal-047) | Plattformen | Web: abgelehnte Maussperre und Vollbildanfragen abfangen, Audioausgabe prüfen |

### K3 · Hoch (34 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [EDT-010](#task-edt-010) | Scripting | Nativen SDK-, Inspector- und Exportablauf auf sauberer Installation abnehmen |
| [EDT-041](#task-edt-041) | Editor | Drag-and-drop von Assets zu externen Anwendungen auf Linux und macOS ergänzen |
| [GFX-013](#task-gfx-013) | Beleuchtung 2D | Lichtmasken und selbstleuchtende Ausschlüsse für 2D einführen |
| [GFX-068](#task-gfx-068) | Rendering 3D | Tiefengenauigkeit in 3D durch umgekehrte Tiefe erhöhen |
| [INP-007](#task-inp-007) | Input | Stabile Controllerzuordnung und Join-on-Press ergänzen |
| [INP-009](#task-inp-009) | Input | Visuellen Action-Map-Editor mit Rebindingvorschau bauen |
| [MEM-003](#task-mem-003) | Architektur und Speicher | Speicherdiagnostik auf Linux und macOS als verifizierten Weg anbieten |
| [PERF-16](#task-perf-16) | Performance | Regressionsschwellen auf kontrollierter CPU-/GPU-Hardware kalibrieren |
| [PERF-25](#task-perf-25) | Web · Speicher | Speicherlimit und erneute Downloads im Web-Player prüfen |
| [PERF-26](#task-perf-26) | Web · Laufzeit | Blockierende Zugriffe bei schon laufenden Downloads prüfen |
| [PERF-27](#task-perf-27) | Web · Laufzeit | Asynchrones Laden im Browser und lange Einzelarbeiten prüfen |
| [PERF-28](#task-perf-28) | Web · Rendering | Ersten Einsatz neuer WebGPU-Pipelines auf Aussetzer prüfen |
| [PERF-29](#task-perf-29) | Android · Start | APK-Update und Zeit bis zum ersten Bild auf Android prüfen |
| [PERF-30](#task-perf-30) | Android · Rendering | Dichte 2D-Beleuchtung auf dem Pixel 9a wieder interaktiv machen |
| [PERF-31](#task-perf-31) | macOS · Physik | Hohe Kosten für das gleichzeitige Versetzen vieler 2D-Körper aufklären |
| [PERF-32](#task-perf-32) | Linux und macOS · Editor | Leerlaufkosten und Reaktionszeit der Dateiüberwachung prüfen |
| [PERF-33](#task-perf-33) | Editor · Projektfenster | Vorschauaufträge und Eingabelatenz nach Assetänderungen prüfen |
| [PERF-34](#task-perf-34) | Launcher · Tooling | Prüfaufwand vor Play bei unverändertem C#-Projekt messen |
| [PERF-35](#task-perf-35) | Editor und CLI · Export | Zwischenkopien beim Erstellen großer Asset-Bundles reduzieren |
| [PERF-36](#task-perf-36) | Video · Laufzeit | CPU-Konvertierung und Texturübertragung pro Videobild messen |
| [PERF-37](#task-perf-37) | C# und Bolt | `AssetManager.FindAll` in den Skriptlaufzeiten nachmessen |
| [PERF-38](#task-perf-38) | Player · Start | Blockierende Initialisierung der Startszene aufschlüsseln |
| [PERF-39](#task-perf-39) | Game UI | Trefferprüfung bei großen interaktiven Oberflächen im Frame messen |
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
| [QAL-051](#task-qal-051) | Plattformen | Web: Bildvergleich für 2D, 3D und Nachbearbeitung über Browser hinweg aufbauen |

### K4 · Sehr hoch (3 offen)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [GFX-018](#task-gfx-018) | Rendering 3D | FBX-Import über klar begrenzten, lizenzierten Importpfad ergänzen |
| [NET-012](#task-net-012) | Networking | NAT-Punchthrough mit definiertem Fallback prüfen und integrieren |
| [QAL-015](#task-qal-015) | Plattformen | Android-ABI-Grenzen explizit machen und zusätzliche Architektur gezielt ausbauen |

## Engine-Prüfung vom 27. Dezember 2026

Die [Prüfmatrix der Engine](Documentation/Engine-Core/Audit-Coverage.md) zeigt je Bereich die untersuchten Fehlerfälle, ausgeführte Tests und ausstehende Prüfungen. Vor dem nächsten Durchgang mit `python scripts/dev/audit_engine.py --check` ermitteln, welche Bereiche sich seit der Prüfung geändert haben.

## Performanceprüfung vom 26. Dezember 2026

[Vorher-Nachher-Messungen und Rohwerte](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md) für Physik, Asset-Registry, CLI, Editor, Funke.UI und Web. Die offenen Aufträge benennen die verbleibenden Zielgeräte und Prüfungen.

**Zuerst prüfen** – Auf dem Pixel 9a überschreitet dichte Beleuchtung das Framebudget deutlich ([PERF-30](#task-perf-30)). Auf dem M5 Pro fällt der 2D-Abgleich bei vielen gleichzeitig versetzten Körpern auf ([PERF-31](#task-perf-31)). Auf Web sind Speicherbindung nach Levelwechseln ([PERF-25](#task-perf-25)) und Blockaden beim Nachladen ([PERF-26](#task-perf-26), [PERF-27](#task-perf-27)) getrennt zu prüfen. Für große Projekte liegt eine reproduzierbare CLI-Messung vor ([PERF-18](#task-perf-18)).

**Umfang und Belege** – Quelltextsuche über 2.124 Dateien der Engine, Player, Editoren, Launcher, CLI, Skriptlaufzeiten, Pakete, Plattformen und Build-Werkzeuge bei `2c4890e8` mit lokalen Änderungen. Die Web-Tickets berücksichtigen den noch nicht eingecheckten Loader. „Codebefund“ bezeichnet einen nachvollziehbaren Arbeitsablauf mit offener Messung. P1 priorisiert die Prüfung, auch wenn die Kosten auf dem Zielgerät noch unbekannt sind.

**Lokale CPU-Proben** – Windows x64, Ryzen 9 7900X, Release `3323b421b45d.dev.engine.dirty.7038219cf9b9`. [Messprogramm](../scripts/benchmarks/performance/README.md) mit `--samples 30 --warmups 5 --repeats 3`, einmal die 121 Standardfälle und separat die 20 Fälle mit `--extended --case-prefix extra-`. Angegeben ist der Median der drei Durchgangsmediane. Die Prüfsummen von Testprogramm und Engine-DLL waren vor und nach jedem Lauf identisch. Ohne Build-Manifest sind die Werte Orientierung für isolierte Aufrufe und keine CI-Referenz für den aktuellen Checkout. Für die CLI wurde wegen einer Header-Warnung im Release-Verzeichnis ein zusammenpassendes Dist-Paar verwendet.

**Abnahme für PERF-18 bis PERF-39** – Den Engpass am vollständigen Ablauf bestätigen, bevor Code geändert wird. Pro Ziel Build, Gerät, Datenmenge und Einstellungen festhalten, kalt und warm getrennt messen. Mindestens drei Läufe je Variante mit Rohwerten und Streuung dokumentieren. Eine Änderung am selben Fall abwechselnd gegen die Ausgangsversion prüfen. Bei unauffälligen Kosten den Auftrag mit Messbeleg schließen. Für fehlende Zielgeräte bleibt die Messung offen.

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
- **GFX-055:** Nicht gemessen ist, dass eine Szene ohne solches Material keine zusätzliche Kopie und keine Mehrkosten zeigt.
- **GFX-066:** Die Kosten von `hdrSceneColor` auf Android sind nicht gemessen.

## Aufträge mit Komplexität K1

<a id="task-edt-066"></a>

### EDT-066 – Überflüssige CJK-Warnung im Player und Dezimalkomma im Fehlerlog beseitigen

**Komplexität:** K1 · **Status:** offen · **Priorität:** P3 · **Art:** Fehler · **Belegstatus:** bestätigt (Log und Code)

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:**

- Fehlt die CJK-Schrift, meldet der Player bei jedem Start `[warning] [Localization] CJK font not installed`, im Web immer. Das Spiel enthält keine CJK-Texte. Die Meldung stammt aus der ImGui-Schrift für Entwicklerwerkzeuge und rät zu einer Sprachauswahl, die es im Spiel nicht gibt.
- Zusammengefasste Script-Fehler schreiben die Zeit in der Sprache des Systems (`in the last 11,8s`). Auswertungen, die einen Punkt erwarten, lesen das falsch.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Gui/ImGuiFonts.hpp`, aufgerufen in `Funke:Funke-Runtime/src/RuntimeImGuiHost.cpp`
- `Funke:Funke-ScriptCore/Source/Funke/Interop/ScriptExceptionLog.cs` (`FormatSummary`)

**Abnahme:**

- [ ] Ein Spiel ohne CJK-Text startet unter Windows und im Web ohne diese Warnung. Wird eine CJK-Sprache gewählt, bleibt der Hinweis erhalten.
- [ ] Die Zeitangabe hat unabhängig von der Systemsprache einen Punkt. Weitere Zahlen in Logtexten von ScriptCore sind mitgeprüft.

<a id="task-qal-052"></a>

### QAL-052 – Splash zeigt in Release-Exporten „Development“

**Komplexität:** K1 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt (Web), aus dem Code abgeleitet (Desktop)

**Herkunft:** Beim Veröffentlichen von Sunburn Keys gefunden (28.12.2026).

**Ausgangslage:** Ein Web-Export mit `funke build --release` zeigt beim Start „Funke 2026.1.0-beta.1 · Web · Development“. `SplashAssetResolve::DefaultSubtitleLine` wählt den Text über die Defines `FUNKE_BUILD_RELEASE` und `FUNKE_BUILD_DEVELOPMENT`. Beide gehören zu den Spielskripten; die Engine selbst wird im Web mit `FNK_DIST` übersetzt. Beide Zweige ohne Treffer liefern „Development“. `RuntimeApplication::GetConfiguration` macht es für den Fenstertitel richtig und liest `ActiveBuildProfile` aus dem Projekt.

**Umgehung im Spiel:** `splashScreen.customText` in `project.json` setzen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Project/SplashAssetResolve.cpp`, `Funke:Funke-Runtime/src/RuntimeSplashLayer.cpp`, `Funke:Funke-UIEditor/src/SplashPreview.hpp`

**Anweisungen:**

1. Profil aus dem geladenen Projekt lesen, so wie beim Fenstertitel.
2. Entscheiden, ob ein Release Engine-Version und Profil überhaupt zeigen soll. Für ausgelieferte Spiele genügt das Logo.

**Abnahme:**

- [ ] Release-Exporte für Windows und Web zeigen nicht „Development“, Development-Exporte weiterhin schon.

<a id="task-qal-046"></a>

### QAL-046 – Screenshots aus Inputscripts immer als PNG benennen

**Komplexität:** K1 · **Status:** offen · **Priorität:** P3 · **Art:** Fehler · **Belegstatus:** bestätigt (Lauf)

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** Der Schritt `"screenshot": "ui.v1"` schreibt eine Datei `ui.v1` ohne Endung. Bildbetrachter und Werkzeuge erkennen sie nicht als PNG. Namen ohne Punkt sind nicht betroffen.

**Umgehung im Spiel:** Keine Punkte in Screenshotnamen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/DevTools/RunAutomation.cpp`
- `Funke:Github-Docs/Documentation/Editor/Testing.md`

**Anweisungen:**

1. `.png` anhängen, wenn der Name nicht bereits darauf endet.

**Abnahme:**

- [ ] `ui.v1` ergibt `ui.v1.png`, `ui.png` bleibt `ui.png`.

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

<a id="task-edt-067"></a>

### EDT-067 – Funke.UI: bei einem abgelehnten Widget-Baum Widget und Feld nennen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Liegt ein einziger Wert außerhalb der erlaubten Grenzen, lehnt `Document::Submit` den ganzen Baum ab. C# wirft dann `ArgumentException: Invalid widget, parent, key, or value.` Die Meldung nennt weder Ansicht noch Widget, Feld oder Wert. Weil der Fehler in `OnUpdate` entsteht, fällt auch der Rest dieses Script-Updates aus, und das in jedem Frame.

**Beleg:** In Fuseline trat der Fehler in einer echten Runde auf und ließ sich 25-mal nachstellen. Auslöser war eine Markierung für einen Gegner fast genau neben der Kamera: `Camera3D.WorldToScreenPoint` liefert dort `true` und Koordinaten über 10.000.000, weil die Tiefe zwar positiv, aber fast null ist. Die Suche war nur mit Zusatzausgaben möglich. Dieselbe Meldung stand auch in Läufen von Battle Cars und MarbleSky; die Auslöser dort sind nicht geklärt.

**Weiterer Auslöser:** `Canvas.Animate` für ein Widget, das noch nicht mit `Submit` übergeben wurde, wirft dieselbe Meldung (am 26.12.2026 nachgestellt). Auch dieser Fall braucht einen eigenen Text.

**Umgehung im Spiel:** Punkte näher als 0,3 m und außerhalb des Bildes werden nicht gezeichnet (`MarksView.cs`).

**Dateien und Einstiegspunkte:**

- `Funke:packages/Funke.UI/src/Document.cpp` (`Valid`, `Document::Submit`)
- `Funke:packages/Funke.UI/src/Bridge.cpp` (`Funke_UI_Submit`)
- `Funke:packages/Funke.UI.CSharp/Source/Package.cs` (`Require`)
- `Funke:Funke-ScriptCore/Source/Funke/Scene/Components3D.cs` (`WorldToScreenPoint`)

**Anweisungen:**

1. Bei Ablehnung Index, Key, Feldname und Wert des ersten ungültigen Widgets merken und in die Ausnahme aufnehmen, möglichst mit dem Namen der Ansicht. Der Normalfall darf nicht langsamer werden.
2. Ungültiges Elternteil, doppelten Key und ungültigen Wert als verschiedene Ursachen melden.
3. In der Beschreibung von `WorldToScreenPoint` darauf hinweisen, dass Punkte nahe der Kameraebene beliebig große Werte liefern, und auf `TryWorldToScreenPoint` mit `ScreenPointStatus.Visible` verweisen.

**Abnahme:**

- [ ] Je ein Test für einen zu großen Wert, NaN und ein fehlendes Elternteil prüft, dass die Meldung Widget und Feld beziehungsweise die Ursache nennt.
- [ ] Der zuletzt gültige Baum bleibt bei einer Ablehnung unverändert.

<a id="task-edt-068"></a>

### EDT-068 – Ungültige Werte in project.json melden, statt sie still zu ersetzen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Die Projektdatei von Fuseline enthielt `"volumetricFog": "Medium"`. Diese Stufe gibt es nicht, nur Off, Low und High. Die Engine nimmt dafür ohne Hinweis `High`, also die teuerste Stufe, und `funke validate` meldet 0 Fehler und 0 Warnungen. Beim nächsten Speichern steht `High` in der Datei. Die Umwandlungen für Partikel, Schatten, Umgebungsverdeckung, Spiegelungen, weiche Schatten und Vollbildmodus verhalten sich genauso.

**Zusätzlich:** `funke package add` schreibt die ganze Datei neu. An einer Kopie nachgestellt mit `funke package add Funke.Physics2D`: andere Reihenfolge der Schlüssel, `collisionMasks` von 7 auf 64 Einträge ergänzt und Zahlen wie `1.4` als `1.399999976158142` geschrieben. Inhaltlich ändert das nichts, macht aber jeden Vergleich in Git unlesbar.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Project/FunkeProjectSerialization.cpp` (`...FromString`)
- `Funke:Funke-Engine/src/Project/FunkeProject.cpp` (`FullscreenModeFromString`)
- `Funke:Funke-Engine/src/Serialization/Json.cpp` (Ausgabe von Zahlen)

**Anweisungen:**

1. Unbekannte Werte beim Laden einmal mit Schlüssel, Wert und erlaubten Werten melden und in `funke validate` als Fehler oder Warnung ausgeben.
2. Werte vom Typ `float` in der kürzesten Form schreiben, die beim Lesen denselben `float` ergibt. Szenen und Prefabs auf dasselbe Verhalten prüfen.
3. Vorhandene Schlüssel beim Speichern an ihrer Stelle lassen und neue anhängen.

**Abnahme:**

- [ ] `funke validate` meldet `"volumetricFog": "Medium"` mit Schlüssel und erlaubten Werten.
- [ ] `funke package add` ändert in einer Projektdatei mit `1.4` und eigener Reihenfolge nur die Module oder Pakete und fehlende Standardwerte.

<a id="task-edt-069"></a>

### EDT-069 – LoadScene aus OnUpdate: sofortiges Entladen des aufrufenden Scripts klären

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** Verhalten bestätigt, Sollverhalten offen

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Aus `OnFixedUpdate` und Physik-Callbacks wird ein Szenenwechsel bis zum Ende des Schritts aufgeschoben (`Scenes.md`). Aus `OnUpdate` läuft `SceneManager.LoadScene` sofort: Die alte Szene samt aufrufendem Script wird zerstört, `OnDestroy` läuft, danach geht der Code hinter dem Aufruf weiter. In Fuseline führte das an zwei Stellen zu `ObjectDisposedException: WidgetCanvas` in `OnUpdate`. Die Dokumentation beschreibt nur den Fall aus dem festen Schritt.

**Umgehung im Spiel:** Der Aufruf, der die Szene wechseln kann, steht als letzter in `OnUpdate`. In automatischen Läufen ohne Ladebildschirm tritt die Ausnahme noch einmal je Matchstart auf, ohne sichtbare Folge. Im normalen Spiel mit `LoadSceneAsync` wurde sie nicht beobachtet.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Scripting/ScriptBindingsScene.cpp`
- `Funke:Github-Docs/Documentation/Engine-Core/Scenes.md` (Abschnitt „From a fixed step“)
- `Funke:Skills/funke/scripting/` (Skill `funke-script-scenes`)

**Anweisungen:**

1. Entscheiden, ob einzelne Szenenwechsel aus allen Script-Callbacks bis zum Ende der Script-Updates warten sollen. Code, der den Rückgabewert oder die neue Szene direkt danach nutzt, muss dabei berücksichtigt werden.
2. Bleibt es beim sofortigen Wechsel, das in Dokumentation, API-Beschreibung und Skill nennen.

**Abnahme:**

- [ ] Ein Test ruft `LoadScene` aus `OnUpdate` auf, greift danach auf eine Komponente des Scripts zu und belegt das festgelegte Verhalten.
- [ ] Dokumentation und Skill beschreiben `OnUpdate` und den festen Schritt.

<a id="task-edt-070"></a>

### EDT-070 – Fehlende Modell- und Materialverweise in Szenen melden

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** bestätigt (Lauf und Code)

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** Ein `MeshRenderer`, dessen `customMesh` und `material` auf nicht vorhandene GUIDs zeigen, zeichnet nichts. `funke validate` meldet dafür 0 Fehler und 0 Warnungen, und auch das Log des Players bleibt leer. In Battle Cars waren so mehrmals ganze Fahrzeugteile unsichtbar, nachdem neue `.glb`-Dateien von einem anderen Prozess eine zufällige GUID bekommen hatten.

**Ursache:** `CheckReferences` prüft nur Schlüssel, die auf `Asset` enden, und `PrefabGUID`. `customMesh`, `material` und andere Verweise mit eigenem Namen, etwa `skyboxMaterial`, `texture` und `particleMesh`, fallen durch.

**Umgehung im Spiel:** Der Generator vergleicht die `.meta`-Dateien selbst mit den erwarteten GUIDs.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-CLI/src/Commands/AssetCommands.cpp` (`CheckReferences`, `KnownGuid`)
- `Funke:Funke-Engine/src/Graphics/` (Auflösung von Mesh und Material zur Laufzeit)

**Anweisungen:**

1. Verweisfelder aus der Komponentenbeschreibung ableiten statt aus der Endung des Schlüssels. Eingebaute Assets und Prefab-Overrides mitprüfen.
2. Im Player und Editor je fehlender GUID einmal warnen, mit Entity und Feld. Dabei keine wiederholte Neuindizierung auslösen, siehe [PERF-23](#task-perf-23).

**Abnahme:**

- [ ] `funke validate` meldet jedes fehlende Verweisfeld mit Datei, Entity und Feldname.
- [ ] Der Player schreibt genau eine Warnung je fehlender GUID.
- [ ] Bestehende Beispielprojekte erzeugen keine falschen Meldungen.

<a id="task-edt-071"></a>

### EDT-071 – Funke.UI: Skalierung einer Pose auf Text und Kinder anwenden

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt (Bild und Code)

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** `Canvas.Animate` mit `Scale = 2` verdoppelt nur den Kasten des Widgets. Die Schrift darin und alle Kinder behalten ihre Größe. Rotation und Deckkraft gelten dagegen auch für die Kinder. Einblendungen, bei denen eine Karte samt Inhalt wächst, sind so nicht möglich.

**Ursache:** `Document.cpp` multipliziert `n.Bounds` mit `pose.Scale`. Die Schriftgröße (`n.Size`) und die Anordnung der Kinder übernehmen den Faktor nicht.

**Umgehung im Spiel:** Größe, Schriftgröße und Lage werden in jedem Frame einzeln berechnet.

**Dateien und Einstiegspunkte:**

- `Funke:packages/Funke.UI/src/Document.cpp` (Anwendung von `n.Transform`)
- `Funke:packages/Funke.UI.CSharp/Source/Package.cs` (`WidgetPose`)

**Anweisungen:**

1. Festlegen, ob `Scale` den ganzen Teilbaum skaliert oder ein eigener Kanal dafür nötig ist. Editor und fertige Bedienelemente nutzen `Scale` bereits, etwa `CircularSlider`.
2. Klickflächen, Clipping, Eckradien, Umrisse und Filter im selben Maß skalieren.
3. Bis zur Lösung in der Beschreibung von `WidgetPose` angeben, dass nur der Kasten skaliert.

**Abnahme:**

- [ ] Eine Karte mit Text und Kindern wächst als Ganzes, und Klicks treffen die sichtbare Fläche.
- [ ] Bildvergleich: Editor, Launcher und vorhandene Bedienelemente bleiben unverändert.

<a id="task-edt-072"></a>

### EDT-072 – Entity.Create mit Position in 3D-Projekten nicht mehr an den Ursprung setzen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P3 · **Art:** Fehler · **Belegstatus:** bestätigt (Lauf und Code)

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** `Entity.Create(name, position)` nimmt einen `Vector3` an, legt aber immer ein `Transform2D` an. Ohne das Modul `Funke.2D` entsteht eine Entity mit `Transform3D` im Ursprung, die Position geht verloren. Das Log nennt nur eine nicht näher bezeichnete Funke.2D-API, nicht `Entity.Create`. Ist `Funke.2D` aktiv, setzt der Aufruf laut Code ohne Meldung eine 2D-Entity in die 3D-Szene. Die Beschreibung verweist auf `Create3D`, die Signatur legt das Gegenteil nahe.

**Umgehung im Spiel:** Überall `Entity.Create3D` verwenden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-ScriptCore/Source/Funke/Scene/Entity.cs` (Überladungen von `Create` mit Position)
- `Funke:Funke-ScriptCore.Analyzers`

**Anweisungen:**

1. Die Überladungen mit `Vector3` als veraltet markieren und auf `Create2D` und `Create3D` verweisen, oder per Analyzer warnen.
2. Die Fehlermeldung für fehlende Module um den aufgerufenen Namen ergänzen.

**Abnahme:**

- [ ] Ein Aufruf in einem 3D-Projekt ergibt eine Warnung beim Kompilieren.
- [ ] Bestehende 2D-Projekte kompilieren weiter.

<a id="task-edt-073"></a>

### EDT-073 – Szenenneustart: Klick-Handler der entladenen Skripte von den UI-Komponenten lösen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt (Lauf und Code)

**Herkunft:** Beim Spiel Sandbox (Projekt LooseMatter) am 28.12.2026 gefunden, Stand `3150c87d` mit lokalen Änderungen.

**Ausgangslage:** Lädt sich die laufende Szene selbst neu (`SceneManager.LoadScene` mit dem eigenen Namen), behalten `Button`, `Interactable` und die übrigen C#-Wrapper ihre Ereignisabonnenten. Beim nächsten Klick laufen zuerst die Handler der entladenen Skripte. Greift einer davon auf eine Komponente zu, bricht der Klick mit `UIEventDispatcher.Tick failed: … is no longer attached to a live entity` ab, und die Handler der neuen Szene werden nicht aufgerufen. Der Button wirkt tot. Mit einem Wechsel über eine andere Szene tritt der Fehler nicht auf.

**Ursache laut Code:** Beim Neustart tragen alte und neue Kopie dieselben UUIDs. `NotifyScriptsEntityDestroyed` entwertet deshalb den Wrapper der alten Entity nicht (`IsPersistentIdLiveInOtherScene`), und die neuen Skripte abonnieren dasselbe Wrapper-Objekt zusätzlich.

**Umgehung im Spiel:** Über eine andere Szene laden oder die Ereignisse in `OnDestroy` abmelden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Scene/SceneEntityDestruction.cpp` (`IsPersistentIdLiveInOtherScene`)
- `Funke:Funke-Engine/src/Scene/SceneManagerLoad.cpp` (`UnloadAllScenesInternal`, danach `AwakeDeferredScripts`)
- `Funke:Funke-ScriptCore/Source/Funke/Scene/Entity.cs` (`s_ManagedComponentStore`)

**Anweisungen:**

1. Zwischen dem Entladen der alten Kopie und `AwakeDeferredScripts` die Wrapper der neu geladenen UUIDs entwerten oder ihre Abonnenten entfernen. Bereits an die neue Szene vergebene Wrapper dürfen dabei nicht ungültig werden.
2. Prüfen, ob ein fehlschlagender Handler die übrigen Handler und Widgets desselben Frames weiter blockieren soll.

**Abnahme:**

- [ ] Ein Test lädt eine Szene mit einem Button über ihren eigenen Namen neu: Ein Klick ruft genau einmal den Handler des neuen Skripts auf, im Log steht kein Fehler.
- [ ] Der Neustart ruft weiterhin `OnAwake` aller Skripte vor dem ersten `OnStart` auf.

<a id="task-inp-012"></a>

### INP-012 – Web: unsichtbaren Mauszeiger nicht in jedem Frame neu beim Browser anfordern

**Komplexität:** K2 · **Status:** offen · **Priorität:** P3 · **Art:** Fehler · **Belegstatus:** Verhalten bestätigt, Ursache vermutet

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Setzt ein Spiel `Cursor.Visible` oder `Cursor.Mode` in jedem Frame auf denselben Wert, ruft die Web-Version jedes Mal `requestPointerLock` auf, solange der Browser die Sperre nicht gewährt. In den Messungen von Fuseline (Chrome ohne Fenster, auf ein Viertel gedrosselte CPU) kostete das 2,3 bis 3,7 % der Rechenzeit und füllte die Konsole mit Fehlern. Auf Touch-Geräten ergibt die Anforderung keinen Sinn.

**Vermutete Ursache:** `Window::SetCursorMode` prüft nicht, ob sich etwas geändert hat. SDL nimmt sein Merkmal für den relativen Modus zurück, wenn der Browser ablehnt, und versucht es deshalb beim nächsten Aufruf wieder.

**Umgehung im Spiel:** Bei Touch-Bedienung bleibt der Zeiger sichtbar.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Core/Window.cpp` (`SetCursorMode`, `ApplyCursorMode`)
- `Funke:External/SDL/src/video/emscripten/SDL_emscriptenmouse.c` (`Emscripten_SetRelativeMouseMode`)

**Abnahme:**

- [ ] Hundert Aufrufe mit demselben Wert lösen höchstens eine Anforderung aus.
- [ ] Nach einem Klick wird die Sperre erteilt, auch wenn die erste Anforderung vor dem Klick abgelehnt wurde oder Escape sie aufgehoben hat.
- [ ] Ohne Maus fordert ein Touch-Gerät keine Sperre an.

<a id="task-perf-17"></a>

### PERF-17 – Physikzugriff auf abgeschaltete Körper im Dist-Player nachmessen

**Komplexität:** K2 · **Status:** teilweise erledigt · **Priorität:** P1 · **Art:** Fehler

[Messung und Verhalten](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md#disabled-3d-bodies) · Windows Release, 1.024 aktive Körper, regulärer Abgleich und 32 Zugriffe auf abgeschaltete Körper **1,2523 → 0,0377 ms**. Die zusätzliche Prüfung kostet bei 100.000 aktiven Einzelabfragen 0,182 ms. Bei 32 aktiven Abfragen samt Abgleich lag der Unterschied in der Streuung.

`EnsureBody` und die Skriptbindungen überspringen abgeschaltete Besitzer sofort. Schreibzugriffe verfallen, Entwicklungsbuilds warnen einmal pro Entity. Tests decken 1.000 Wiederholungen, Eltern, neue und erneut aktivierte Körper sowie Stapelzugriffe ab. 2D-Körper und `CharacterController3D` verwenden keinen solchen Weltabgleich.

- [ ] Dieselben Skripte mit beiden Dist-Playern vergleichen. Flug über die Stadt und Polizeieinsatz mit fünf Sternen bei elf geladenen Szenenteilen erneut aufzeichnen, inklusive p99 und Hauptthreadprofil. Die Messung vom 25.12. mit geändertem Spielskript (Flug 14,1 → 6,95 ms, p99 17,8 → 8,9 ms) ist kein Nachweis für die Engine-Änderung.

[Jolt-Kapazitätsgrenze unter Windows](Documentation/Engine-Core/Physics-and-Asset-Queries-2026-12.md#jolt-capacity) · Bei 65.536 belegten Plätzen und 4.096 wartenden Körpern sank der reguläre Abgleich mit Release-Logging von **35,257 auf 0,090 ms**. Ein Test prüft 1.000 Zugriffe, die Freigabe eines Platzes durch eine andere Szene und die erneute Erzeugung beim nächsten Abgleich.

<a id="task-perf-18"></a>

### PERF-18 – Dateisuche bei `funke validate` unter Linux und macOS nachmessen

**Komplexität:** K2 · **Priorität:** P1 · **Status:** teilweise erledigt

[Windows Release und Testdaten](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md#cli-validation) · Der Validator verwendet für fünf Prüfungen eine gemeinsame sortierte Dateiliste. Shaderdiagnostik läuft parallel. Bei 5.000 zusätzlichen Assets sank die gesamte Prozesszeit von **972,42 auf 607,91 ms**, bei 500 von **200,28 auf 171,75 ms**. Ohne Zusatzdateien kein belastbarer Unterschied. Die CLI-Tests prüfen unter anderem Reihenfolge, fehlende und verwaiste Metas, Schreibschutz, JSON und `--strict`.

- [ ] Unter Linux und macOS mit denselben Projekten wiederholen. Kaltstart, Sortierung und Lesen der Metadaten getrennt aufschlüsseln. Bei defekten Shadern und gemischter Groß-/Kleinschreibung Ausgabe und Exitcode mit der Ausgangsversion vergleichen.

<a id="task-perf-19"></a>

### PERF-19 – „Add Component“ nach Skript-Reload und bis zur ersten Anzeige prüfen

**Komplexität:** K2 · **Priorität:** P2 · **Status:** teilweise erledigt · Desktop

[Windows Release, 20.000 Dateien](Documentation/Engine-Core/Sliced-Loading-and-Tools-2026-12.md#add-component) · Zehnmalige Vorbereitung der Menüzeilen bei 100 C#-Dateien **244,01 → 47,87 ms**, bei 2.000 **1.403,57 → 159,15 ms**. Die Dateizugriffe auf C#-Quellen sanken von 20.000 auf 2.000. Die Dateiüberwachung erkannte neue, umbenannte und gelöschte Klassen vor der Kompilierung.

- [ ] Zeit vom Klick bis zur ersten bedienbaren Zeile messen. Bei 2.000 Skripten benötigt bereits die erste Vorbereitung noch 152 ms. Neue, umbenannte und gelöschte Klassen nach echtem C#-Reload prüfen, einschließlich der Zuordnung zur Quelldatei.

<a id="task-perf-21"></a>

### PERF-21 – Blockade beim Löschen großer Projektkopien prüfen

**Komplexität:** K2 · **Priorität:** P2 · **Status:** offen · **Beleg:** Codebefund · beide Desktop-Launcher

`Funke-UILauncher/src/Dialogs.cpp` und `Funke-Launcher/src/Systems/LauncherLayerProjectDialogs.cpp` rufen nach der letzten Bestätigung `DeleteProjectFromDisk` direkt auf. `LauncherLayerProjectTasks.cpp` führt `remove_all` vor der Rückkehr zur Oberfläche aus.

- [ ] Nur eigens erzeugte Wegwerfprojekte mit 1.000 / 50.000 Dateien verwenden. Längste Eingabepause und Gesamtdauer messen, auch mit gesperrter Datei. Bei Verlagerung auf einen Worker beide Bestätigungen, Pfadprüfung, Fehleranzeige und Registerpflege erhalten. Gleichzeitiges Öffnen oder erneutes Löschen desselben Projekts ausschließen.

<a id="task-perf-22"></a>

### PERF-22 – Szenenwechsel mit gehaltenen Clips und Texturen nachmessen

**Komplexität:** K2 · **Priorität:** P2 · **Status:** teilweise erledigt · **Beleg:** [Windows Release mit Miniaudio und D3D12](Documentation/Engine-Core/Platform-Loading-Measurements-2026-12.md#scene-cleanup)

Die Sammelfreigabe durchsucht Pfadaliase und Sound-Slots einmal. Ohne explizit gehaltene Assets entfällt die GUID-Suche für die Freigabe. Bei 100 / 1.000 / 5.000 Clips mit je zwei Pfaden sank der Median von 7,97 / 80,19 / 478,06 auf 0,165 / 1,54 / 8,60 ms. Bei 500 Texturen sank er von 20,24 auf 0,53 ms. Mit einer gehaltenen Textur blieben es rund 20 ms.

- [ ] Bei echten Szenenwechseln den längsten Frame und die GUID-Suchen mit einzelnen gehaltenen Assets messen. Den Aufwand bei der Freigabe anderer Assets senken. Aliase, ausgetauschte Dateien, aktive Stimmen, wartende Anfragen und mehrfaches Halten absichern.

<a id="task-perf-23"></a>

### PERF-23 – Dateizugriffe beim Laden defekter Szenen prüfen

**Komplexität:** K2 · **Priorität:** P1 · **Status:** teilweise erledigt

[Windows Release, 10.000 Assets](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md#missing-asset-references) · Für 100 unterschiedliche fehlende IDs innerhalb eines `PrefabReadScope` **100 → 1 Neuindizierung**, **5.301,74 → 54,58 ms**. Eine einzelne neue ID benötigte 51,87 → 53,96 ms. Verschachtelte Lesevorgänge teilen den Scan. Außerhalb des Lesevorgangs bleibt die Nachsuche erhalten. Tests prüfen explizite Änderungen und Dateien vor dem Watcher-Ereignis.

[Szenenstart unter Windows](Documentation/Engine-Core/Startup-and-Prefab-Measurements-2026-12.md#startup-scenes) · Bei 100 fehlenden Textur-IDs bis zum ersten vollständigen Frame genau ein weiterer Verzeichnisdurchlauf in Editor und Player. Der Player erreichte diesen Frame mit der neuen Metadatenverarbeitung nach 418 ms, der Editor nach 549 ms. Tests decken verschobene und im Manifest fehlende Prefabs sowie geänderte Projektwurzeln ab. Bei abweichender Schreibweise des absoluten Projektpfads fällt die Auflösung nur einmal pro Frame an.

[Asynchrones Laden unter Windows](Documentation/Engine-Core/Sliced-Loading-and-Tools-2026-12.md#sliced-recovery) · Bei 32 fehlenden Audio-IDs und 10.501 Assets mit einer Entity pro Aufruf **32 → 1 Neuindizierung**, **1.908,52 → 58,27 ms**. Bei acht Entities pro Aufruf **234,19 → 57,83 ms**. Änderungen, explizite Synchronisierung und zwischenzeitliche Neuindizierungen erlauben eine erneute Suche.

[Verbleibender Verzeichnisdurchlauf](Documentation/Engine-Core/Physics-and-Asset-Queries-2026-12.md#recovery-scans) · Bei einem fest zugewiesenen CPU-Kern und einer Entity pro Aufruf **61,21 → 51,62 ms**. Ohne feste Zuweisung streuten die Ergebnisse stark, bei acht Entities pro Aufruf gab es auch eine Verschlechterung.

[Metadaten und fehlende IDs unter Windows](Documentation/Engine-Core/Registry-and-Script-Startup-2026-12.md#recovery) · Bei 10.501 Assets sank die Zeit für eine fehlende ID direkt nach dem Ungültigmachen des Index von **89,93 auf 37,60 ms** (ein statt zwei Durchläufe). Die erneute Suche nach anderen fehlenden IDs dauerte **48,66 → 39,77 ms**, mit fester CPU-Zuweisung **45,56 → 38,95 ms**. Bei 100 fehlenden Textur-IDs erreichte der Editor den ersten vollständigen Frame nach 475 statt zuvor 512 ms. Im Player blieb die Änderung innerhalb der Streuung.

[Verzeichnisaufteilung und Snapshot unter Windows](Documentation/Engine-Core/Registry-Scan-and-Snapshot-2026-12.md#recovery) · Bei 10.501 Assets dauerte die erneute Suche nach einer fehlenden ID **37,85 → 13,13 ms**, direkt nach dem Ungültigmachen **37,46 → 13,06 ms**. Von 42 einzelnen Suchen überschritten noch 4 statt 42 die Grenze von 16,67 ms. Auf einer logischen CPU dauerte die Suche **40,32 → 37,77 ms**, der erste vollständige Player-Frame bei 100 fehlenden Textur-IDs ohne Splash **421 → 406 ms**. Die Ordner werden parallel gelesen. Die Reihenfolge für die Vergabe doppelter GUIDs bleibt erhalten.

[10.000 Dateien in einem Unterordner](Documentation/Engine-Core/Flat-Registry-Scans-2026-12.md#registry-operations) · Unter Windows sank die Dauer der erneuten Suche nach einer fehlenden ID von **23,60 auf 15,96 ms**. Von 54 Suchen überschritten noch 25 statt 54 die Grenze von 16,67 ms. Mit zwei logischen CPUs sank die Dauer von **20,17 auf 14,69 ms**. Die erste Synchronisierung ohne Snapshot dauerte **207,54 → 184,44 ms**, davon entfielen noch 149,26 ms auf Metadaten. Der Player ohne Splash nahm die erste simulierte Eingabe nach **466,88 statt 485,70 ms** an.

- [ ] Die verbleibende Suche über mehrere Frames verteilen. Einzelne Dateizugriffe bis zur ersten angenommenen Eingabe auf einem Gerät mit wenigen Kernen und kaltem Dateisystem-Cache erfassen. Änderungen während des Suchlaufs und die Reihenfolge bei doppelten GUIDs prüfen.

<a id="task-perf-41"></a>

### PERF-41 – Funke.UI: bewegte Pfade ohne neue Textur in jedem Frame zeichnen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** Codebefund

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** Ändert sich die Form, Größe oder Farbe eines `Kind.Path` in jedem Frame, rastert die CPU ihn jedes Mal neu und legt eine neue Textur an. In Battle Cars gehörten solche Pfade zu den größten Kosten der Oberfläche; die Einzelwerte sind hier nicht festgehalten. Einzelne Kreisbögen zeichnet seit dem 23.12.2026 die GPU direkt, alle anderen Pfade nicht.

**Umgehung im Spiel:** Bewegte Pfade sind durch einfache Kästen, Kreisbögen und feste Formen ersetzt.

**Dateien und Einstiegspunkte:**

- `Funke:packages/Funke.UI/src/PackageEntry.cpp` (Pfad-Cache, `CreateRuntimeTexture`)
- `Funke:packages/Funke.UI/src/PathShape.cpp` (`Rasterize`)

**Anweisungen:**

1. Kosten eines Pfads messen, der sich in jedem Frame ändert: CPU-Zeit, Texturen und Speicher.
2. Nur bei nachgewiesenem Bedarf vorhandene Texturen gleicher Größe wiederverwenden oder reine Farbwechsel ohne Neurastern zeichnen.
3. Die Grenze in der Funke.UI-Dokumentation nennen.

**Abnahme:**

- [ ] Messwerte vorher und nachher liegen vor, oder der Auftrag ist mit Messbeleg geschlossen.
- [ ] Bildvergleich: Pfade sehen unverändert aus.

<a id="task-pm-27"></a>

### PM-27 – Physikabfragen vor dem ersten festen Schritt einer Szene beantworten

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** bestätigt (Lauf und Code)

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** Eine Szene mit einem `BoxCollider3D` als Boden, darüber ein Script, das mit `Physics3D.Raycast` senkrecht nach unten misst (`--fixed-step 60`):

| Zeitpunkt | `LoadScene` | `PreloadSceneAsync` und `ActivateAsync` |
| --- | --- | --- |
| `OnAwake` | kein Treffer | kein Treffer |
| `OnStart` | Treffer | **kein Treffer** |
| erstes `OnUpdate` | Treffer | **kein Treffer** |
| sechstes `OnUpdate` | Treffer | Treffer |

Es gibt keine Warnung. Wer Figuren in `OnStart` auf den Boden setzt, bekommt nur nach dem Vorladen falsche Positionen.

**Ursache:** Die Körper entstehen erst in `PhysicsSystem3D::FixedUpdateLoadedScenes`. `FindQueryWorld` legt für eine Abfrage weder eine Welt an noch gleicht es sie ab. Ohne vorherigen festen Schritt findet die Abfrage deshalb nichts.

**Umgehung im Spiel:** Der Boden wird erst nach dem ersten festen Schritt abgefragt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics3D/PhysicsSystem3D.cpp` (`FindQueryWorld`, `GetWorld`)
- `Funke:Funke-Engine/src/Scripting/ScriptBindingsPhysics3D.cpp` (`FindActiveQueryWorld`)
- `Funke:Funke-Engine/src/Scene/SceneManagerAsync.cpp` (`ActivatePreloadedScene`)

**Anweisungen:**

1. Die Welt einer aktivierten Szene einmal abgleichen, bevor `OnStart` läuft, oder bei der ersten Abfrage. Nicht bei jeder Abfrage neu abgleichen, siehe [PERF-17](#task-perf-17).
2. Verhalten in `OnAwake` festlegen und dokumentieren.
3. 2D-Physik auf denselben Ablauf prüfen; sie wurde hier nicht getestet.

**Abnahme:**

- [ ] Nach `LoadScene`, additivem Laden und Vorladen trifft derselbe Raycast in `OnStart`.
- [ ] Ein Test deckt eine vorgeladene Szene mit reinen Collidern ohne `Rigidbody3D` ab.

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

<a id="task-qal-040"></a>

### QAL-040 – Lokale Pfade und Windows-Benutzernamen aus exportierten Spielen entfernen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Ein Release-Export enthält absolute Pfade des Build-Rechners und damit den Windows-Benutzernamen. Wer ein Spiel weitergibt, gibt ihn mit weiter. Im Windows-Release von Fuseline (25.12.2026) betrifft das sechs Dateien:

| Datei | Verschiedene Pfade | Beispiel |
| --- | ---: | --- |
| `Funke-Engine.dll` | 425 | Quelldateien von Dawn |
| `<Spiel>.exe` | 5 | `EntryPoint.hpp` |
| `SDL3.dll` | 3 | `SDL_gpu.c` |
| `Pkg.Funke.UI.Native.dll` | 2 | `ComponentUtils.hpp` |
| `Funke-ScriptCore.dll` | 1 | PDB-Pfad |
| `<Spiel>.dll` | 1 | PDB-Pfad im Projektordner des Entwicklers |

Der Web-Export ist ebenfalls betroffen. Im Repository fand sich keine Einstellung, die solche Pfade kürzt. `Funke-ScriptCore.csproj` erzeugt auch für Release ein PDB.

Auch Bilder können betroffen sein: In Battle Cars trugen 166 von Blender geschriebene PNGs den Pfad der `.blend`-Datei als Textblock, und der Export übernimmt sie unverändert (`Tools/plain_pictures.py` entfernt sie dort).

**Umgehung im Spiel:** Nur für die Web-Seite ersetzt `Tools/web/pack.py` den Namen und berechnet die Prüfsummen neu. Der Windows-Export enthält ihn weiterhin.

**Dateien und Einstiegspunkte:**

- `Funke:Directory.Build.props`, `Funke:premake5.lua`, Build von Dawn und SDL
- `Funke:Funke-ScriptCore/Funke-ScriptCore.csproj` und die Projektvorlage für Spiele
- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp`, `Funke:platforms/Funke.Platform.Web/Builder/build.py`

**Anweisungen:**

1. C#: `PathMap` für Dist und Exporte setzen. C++: `__FILE__` und PDB-Pfad kürzen (MSVC `/d1trimfile` und `/PDBALTPATH`, Clang `-ffile-prefix-map`). Stacktraces und Crash-Dumps müssen sich mit den PDBs weiter auflösen lassen.
2. Vorgebaute Bibliotheken wie Dawn mit denselben Einstellungen neu bauen.
3. Nach dem Export alle Dateien auf den Pfad des Repositorys, des Projekts und des Benutzerordners prüfen und Treffer mit Dateinamen melden, in ASCII und UTF-16.

**Abnahme:**

- [ ] Release-Exporte für Windows, Web und Android enthalten keinen dieser Pfade.
- [ ] Ein Test schlägt fehl, wenn ein Pfad wieder auftaucht.
- [ ] Ein absichtlich ausgelöster Absturz lässt sich mit den aufbewahrten PDBs auflösen.

<a id="task-qal-041"></a>

### QAL-041 – Liegengebliebene Zwischenordner abgebrochener Exporte aufräumen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P3 · **Art:** Fehler · **Belegstatus:** bestätigt

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Der Export baut in `Builds/.<Name>.staging-<Zahl>` und löscht den Ordner im Destruktor von `BuildStagingDirectory`. Wird der Prozess beendet, läuft dieser nicht, und kein späterer Export räumt auf. Am 26.12.2026 lagen in vier Projekten fünf solche Ordner mit zusammen rund 190 MB, der älteste vom 21.10.2026. Bei Fuseline blieb einmal ein Ordner mit 313 MB zurück.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp` (`BuildStagingDirectory`)

**Anweisungen:**

1. Vor einem Export verwaiste Zwischenordner desselben Ziels löschen. Ein Ordner gilt nur als verwaist, wenn er die Kennung des Exports enthält und kein laufender Export ihn benutzt, etwa über eine gesperrte Datei oder Prozess-ID mit Startzeit.
2. Ordner mit `backup` nicht ungeprüft löschen: Bricht der Austausch am Ende ab, enthalten sie die einzige fertige Version. Fehlt das Ziel, diese Version zurückholen.

**Abnahme:**

- [ ] Nach einem beendeten Export entfernt der nächste den alten Zwischenordner.
- [ ] Zwei gleichzeitige Exporte in verschiedene Ziele desselben Projekts stören sich nicht.
- [ ] Ordner ohne Kennung bleiben unangetastet.

<a id="task-qal-042"></a>

### QAL-042 – Veraltete Objektdateien nach abgebrochenem oder überlapptem Dist-Build erkennen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** Folge bestätigt, Auslöser vermutet

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Am 24.12.2026 meldete der Export Erfolg, das Spiel blieb aber am Splash stehen. 40 von 345 Objektdateien der Dist-Engine waren älter als eine Änderung an `Time.hpp`, von der sie abhängen. Weitere Exporte kompilierten sie nicht neu, daher blieb der Fehler auch in der nächsten Version. Testläufe benutzen den Release-Player und zeigten ihn nicht. Nach dem Löschen von `Microsoft.Build.CPPTasks.CL.read.1.tlog` und `...write.1.tlog` und einem neuen Build lief das Spiel.

**Vermutete Auslöser:** Ein zuvor abgebrochener `funke build` hat die Abhängigkeitslisten unvollständig hinterlassen (18 Objektdateien hatten gar keinen Eintrag), oder eine andere Sitzung änderte den Header während des Kompilierens. Beides wurde nicht gezielt nachgestellt. QAL-037 deckt den Fall nicht ab, weil dort Player und DLL verglichen werden, hier aber Dateien innerhalb der DLL auseinanderliefen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Tooling/src/Project/FunkeProjectBuild.cpp` (MSBuild-Aufruf)
- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp`
- `Funke:Funke-Tooling/src/Project/PackageBuildCache.hpp` (liest diese Listen bereits für Pakete)
- `Funke:scripts/dev/Build.ps1`

**Anweisungen:**

1. Beide vermuteten Auslöser in einem eigenen Buildordner nachstellen.
2. Vor dem Linken prüfen, ob jede Objektdatei einen Eintrag hat und neuer ist als ihre Abhängigkeiten. Betroffene Dateien neu kompilieren und das im Log nennen.
3. Einen Abbruch markieren, damit der nächste Build diese Prüfung sicher ausführt.

**Abnahme:**

- [ ] Nach einem Abbruch mitten im Kompilieren und einer Header-Änderung liefert der nächste Export ein lauffähiges Spiel ohne Handarbeit.
- [ ] Ein Build ohne Änderungen wird durch die Prüfung nicht spürbar langsamer (Messwert angeben).

<a id="task-qal-043"></a>

### QAL-043 – Web: PlayerPrefs beim Verlassen der Seite speichern

**Komplexität:** K2 · **Status:** offen · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** Codebefund, im Browser nicht eigens nachgestellt

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** `PlayerPrefs` werden beim Beenden, beim Pausieren und bei `PlayerPrefs.Save` geschrieben. Ein Browser-Tab wird geschlossen, ohne dass das Spiel endet. `WebMain.cpp` ruft bei `pagehide` nur `FS.syncfs` auf; das sichert bereits geschriebene Dateien, aber keine Werte, die noch im Speicher stehen. Einstellungen können so nach dem Schließen verloren sein. Die Dokumentation verspricht, dass `PlayerPrefs` ein Neuladen überstehen.

**Umgehung im Spiel:** Auf Web ruft das Spiel einmal pro Sekunde `PlayerPrefs.Save` auf (`SceneFlow.cs`).

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.Web/Native/WebMain.cpp` (`FunkeWeb_MountStorage`)
- `Funke:Funke-Engine/src/Core/Application.cpp` (`EnterBackground`)
- `Funke:Funke-ScriptCore/Source/Funke/Interop/ScriptInstanceManager.Events.cs` (`RaiseApplicationPaused`)

**Anweisungen:**

1. Zuerst nachstellen: Wert setzen, Tab schließen, Seite neu öffnen.
2. Bei `visibilitychange` auf `hidden` und bei `pagehide` das Pausenereignis auslösen und danach `FS.syncfs` starten. IndexedDB schreibt asynchron, deshalb nicht allein auf `pagehide` verlassen.
3. `OnApplicationPaused` auf Web dokumentieren.

**Abnahme:**

- [ ] Ein ohne `Save` gesetzter Wert ist nach Schließen und erneutem Öffnen vorhanden, geprüft in Chrome und Safari.
- [ ] Ein Tabwechsel löst das Pausenereignis genau einmal aus.

<a id="task-qal-044"></a>

### QAL-044 – Gleichzeitige Web-Exporte im gemeinsamen Cache gegeneinander absichern

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt (einmal aufgetreten, Code geprüft)

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** Zwei Web-Exporte verschiedener Projekte liefen gleichzeitig. Einer brach mit `ninja: error: failed recompaction: Permission denied` und `CMake configure (web, C#) failed` ab. Ein späterer Lauf allein war erfolgreich.

**Ursache:** `build.py` leitet den Buildordner aus Toolchain, Engine-Schlüssel, Konfiguration und Modulen ab. Zwei Projekte mit gleichen Modulen teilen sich also denselben Ordner im `PlatformCache`. Eine Sperre fand sich weder im Builder noch im Platform-SDK.

**Umgehung:** Web-Exporte nacheinander starten.

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.Web/Builder/build.py` (`build_dir`)
- `Funke:scripts/platform/funke_platform_sdk/cache.py`

**Anweisungen:**

1. Eine Sperre je Buildordner einführen, die auf den anderen Export wartet und das meldet. Sie muss nach einem Absturz von selbst frei werden.
2. Android- und iOS-Builder sowie das erste Bauen von SDL und Dawn auf denselben Fall prüfen.

**Abnahme:**

- [ ] Zwei gleichzeitig gestartete Web-Exporte verschiedener Projekte werden beide fertig.
- [ ] Ein abgebrochener Export blockiert den nächsten nicht.

<a id="task-qal-045"></a>

### QAL-045 – Run.ps1: Paketabhängigkeiten auch mit dem privaten Player-Abbild auflösen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P2 · **Art:** Fehler · **Belegstatus:** bestätigt (Vergleich zweier Läufe)

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** Ein Projekt listet nur `Funke.UI.CSharp`. Der Player aus `bin` lädt die Abhängigkeit mit (`Also loading dependencies not listed in project.json: Funke.UI`). Startet `Run.ps1` dasselbe Projekt mit seinem Player-Abbild, steht im Log nur `Loaded 0 package(s).`, und erst das Script scheitert mit `The Funke.UI native package is not loaded`. Dasselbe Projekt läuft also normal und scheitert im Testlauf.

**Vermutete Ursache:** Das Abbild liegt unter `bin-int/_agent/run/players`, und von dort findet der Player den Engine-Ordner mit den Paketmanifesten nicht. `LogResolutionIssues` übergeht angeforderte Pakete ohne Manifest ohne Meldung, weil das in ausgelieferten Spielen normal ist.

**Umgehung im Spiel:** `Funke.UI` und `Funke.UI.CSharp` stehen beide in `project.json`.

**Dateien und Einstiegspunkte:**

- `Funke:scripts/dev/Run.ps1` (`$playerSnapshot`)
- `Funke:Funke-Engine/src/Core/PackageHost.cpp` (`LogResolutionIssues`, `DiscoverPackageManifests`)
- `Funke:Funke-Engine/src/Project/FunkeProject.cpp` (`ResolveEngineRoot`)

**Anweisungen:**

1. Dem Abbild den Engine-Ordner mitgeben.
2. Wenn ein Projekt Pakete anfordert und keines davon geladen oder gefunden wurde, eine Warnung mit den Namen schreiben. Ausgelieferte Spiele dürfen dadurch keine falschen Warnungen bekommen.

**Abnahme:**

- [ ] Beide Startwege laden dieselben Pakete.
- [ ] Ein Projekt mit einem nicht auffindbaren Paket nennt es im Log.

<a id="task-qal-047"></a>

### QAL-047 – Web: abgelehnte Maussperre und Vollbildanfragen abfangen, Audioausgabe prüfen

**Komplexität:** K2 · **Status:** offen · **Priorität:** P3 · **Art:** Prüfauftrag · **Belegstatus:** im Browser beobachtet, Ursache nicht verfolgt

**Herkunft:** Beim Bau des Spiels Battle Cars gefunden (22. bis 24.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` mit lokalen Änderungen geprüft.

**Ausgangslage:** Beim Web-Export von Battle Cars in Chrome ohne sichtbares Fenster traten auf:

- Lehnt der Browser Maussperre oder Vollbild ab, erscheint eine nicht abgefangene Ausnahme, zum Beispiel `The root document of this element is not valid for pointer lock.` Das Spiel lief weiter. In eingebetteten Seiten ist eine Ablehnung ein normaler Fall.
- Chrome warnt bei jedem Start `The ScriptProcessorNode is deprecated. Use AudioWorkletNode instead.` Die Einstellungen des Web-Builds aktivieren kein AudioWorklet. Bei einer Umstellung den [Test für die Audioausgabe beim Beenden](Documentation/Engine-Core/Web-Rendering.md#device-loss-and-shutdown) mit und ohne Klick wiederholen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Core/Window.cpp` (`SDL_SetWindowFullscreen`, `SDL_SetWindowRelativeMouseMode`)
- `Funke:Funke-Engine/src/Audio/Backends/MiniaudioImplementation.cpp`
- `Funke:platforms/Funke.Platform.Web/Native/CMakeLists.txt`

**Anweisungen:**

1. Beide Ablehnungen in einem `iframe` ohne passende Rechte nachstellen. Danach den Fehler abfangen und dem Spiel den tatsächlichen Zustand melden.
2. Voraussetzungen für AudioWorklet klären. Mit gemeinsamem Speicher verlangt es eine isolierte Seite, und C#-Spiele werden heute ohne Threads gebaut. Umstellen nur, wenn es ohne diese Einschränkung geht.

**Abnahme:**

- [ ] Eine Ablehnung erzeugt keine nicht abgefangene Ausnahme, und die Abfrage des Zustands liefert den echten Wert.
- [ ] Für die Audioausgabe liegt eine begründete Entscheidung vor.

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

<a id="task-gfx-068"></a>

### GFX-068 – Tiefengenauigkeit in 3D durch umgekehrte Tiefe erhöhen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** bestätigt (Bild, Rechnung und Code)

**Herkunft:** Beim Bau des Spiels Fuseline gefunden (23. bis 25.12.2026), am 26.12.2026 gegen den Stand `2c4890e8` geprüft.

**Ausgangslage:** Die 3D-Szene zeichnet mit `Depth24PlusStencil8` und gewöhnlicher Tiefe (nah 0, fern 1). Mit einer Nahebene von 0,02 m, wie sie eine Ego-Kamera mit Händen und Waffe braucht, lassen sich rechnerisch erst Abstände von etwa 5 mm auf 40 m und 17 mm auf 75 m unterscheiden. In Fuseline flimmerten deshalb Plakate und Schilder, im Zielfernrohr deutlich sichtbar.

**Umgehung im Spiel:** Nahebene auf 0,05 m erhöht, Schilder dicker gebaut und flache Auflagen weiter von der Wand gesetzt. Der Kamera-Skill nennt als Regel `far / near` bis etwa 10.000.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Components/Graphics/Camera3DComponent.cpp` (`GetProjectionMatrix`)
- `Funke:Funke-Engine/src/Graphics/Framebuffer.cpp`, `Renderer3DPipelines.cpp`, `Renderer3DAmbientOcclusion.cpp`, `Renderer3DSceneInputs.cpp`
- Alle Shader, die Tiefe lesen: Umgebungsverdeckung, Spiegelungen, Nebel, weiche Partikel, eigene Effekte der Spiele

**Anweisungen:**

1. Fließkomma-Tiefe (`Depth32Float`, mit Stencil `Depth32FloatStencil8`) mit umgekehrter Tiefe umsetzen. Umgekehrte Tiefe bringt nur zusammen mit dem Fließkommaformat etwas. Unterstützung auf Android und im Web vorher prüfen.
2. Löschwert, Vergleich, Tiefenversatz, Gizmos und Umrisse gemeinsam umstellen. Schattenkarten getrennt betrachten.
3. Eigene Shader, die Tiefe lesen, nicht still brechen: Hilfsfunktionen anbieten und den Wechsel dokumentieren.

**Abnahme:**

- [ ] Zwei Flächen mit 5 mm Abstand sind bei Nahebene 0,02 m auf 75 m stabil getrennt, unter Windows, auf dem Pixel 9a und im Web.
- [ ] Bestehende 3D-Beispiele sehen bis auf verschwundenes Flimmern gleich aus.
- [ ] Bildzeit und Speicher sind vorher und nachher gemessen.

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

<a id="task-perf-25"></a>

### PERF-25 – Speicherlimit und erneute Downloads im Web-Player prüfen

**Komplexität:** K3 · **Priorität:** P1 · **Status:** teilweise erledigt · **Beleg:** [Chrome mit Web-Loader](Documentation/Engine-Core/Platform-Loading-Measurements-2026-12.md#web-pack-cache) · Web ohne Threads, `onDemandAssets`

Nach 16 Leveln belegten die Paketpuffer mit `assetPackCacheMiB=64` noch 64 statt 128 MiB. Zehn gleichzeitig aktive Level durften 80 MiB behalten. Auf der gesamten Strecke mit Rückweg und additivem Laden stieg das Datenvolumen ohne HTTP-Cache von 128 auf 208 MiB. Der Wert 0 behält alle Pakete.

- [ ] Im vollständigen Export dieselbe Strecke mit und ohne HTTP-Cache durchlaufen. Browser-RSS, Wasm, GPU-Speicher, Netzbytes und längsten Frame erfassen. Aktive und vorgeladene Szenen, geteilte Pakete und dynamische synchrone Wiederzugriffe mit [PERF-26](#task-perf-26) verfolgen.

**Voraussetzungen und Abhängigkeiten:** Lauffähiger Export mit dem lokal vorliegenden Web-Loader, Desktop- und Mobilbrowser.

<a id="task-perf-26"></a>

### PERF-26 – Blockierende Zugriffe bei schon laufenden Downloads prüfen

**Komplexität:** K3 · **Priorität:** P1 · **Status:** teilweise erledigt · Web ohne Threads, `onDemandAssets`

[Chrome, 2 MiB pro Paket](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md#web-pack-reads) · Ein synchroner Zugriff im selben JavaScript-Aufruf erfüllt die vorgemerkte asynchrone Anfrage mit. **2 → 1 HTTP-Abruf**, bei 20 ms Serververzögerung **57,05 → 35,85 ms**, bei 150 ms **317,05 → 166,45 ms**. Nach abgeschlossenem Preload in beiden Varianten 0,30 ms ohne synchronen Netzabruf.

- [ ] Im vollständigen Wasm-Player die Zeit bis zum ersten sichtbaren Bild messen. Für reguläre Szenenwechsel null synchrone Netzabrufe nachweisen. Bei bereits laufendem Fetch gab es weiterhin zwei Abrufe und rund 312 ms Pause bei 150 ms Serververzögerung. Aufrufer ermitteln und Vorladen abwarten, wo der synchrone Zugriff vermeidbar ist.

**Voraussetzungen und Abhängigkeiten:** Web-Loader aus dem Arbeitsstand, Export mit tatsächlich ausgelagertem Asset und leerem Browsercache.

<a id="task-perf-27"></a>

### PERF-27 – Asynchrones Laden im Browser und lange Einzelarbeiten prüfen

**Komplexität:** K3 · **Priorität:** P1 · **Status:** teilweise erledigt

[Kooperativer Ladepfad unter Windows](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md#cooperative-texture-loading) · Mit 500 lokalen PNGs und 2 ms Budget **501 → 252 Pump-Aufrufe**. Der Loader schätzt vor einer weiteren Dekodierung die verbleibende Zeit anhand der bisherigen Kosten. p99 je Aufruf stieg von **1,04 auf 1,97 ms**. Ohne Framepausen blieb die Gesamtdauer gleich. Eine große Textur blockierte weiterhin rund 10 ms.

[Szenenvorbereitung ohne Threads unter Windows](Documentation/Engine-Core/Scene-Preparation-and-Editor-Previews-2026-12.md#threadless-scene-preparation) · Bei 2 ms Budget sank der Median des längsten Aufrufs für 64 Szenendateien von **18,82 auf 2,28 ms** und für 256 parallele Prefab-Verweise von **51,49 auf 2,24 ms**. Dafür stieg die Zahl der Aufrufe von 2 auf 11 bzw. 9 auf 32. Bei 64 verschachtelten Prefabs sank sie von **66 auf 9**.

[PNG-Dekodierung mit vorliegenden Bytes](Documentation/Engine-Core/Texture-Decoding-and-Preview-Dependencies-2026-12.md#png-decoding) · In WebAssembly unter Node sank die Dekodierzeit eines RGBA-Bildes mit 2.048 × 2.048 Pixeln ohne Zeilenfilter von **3,56 auf 1,64 ms**, mit Paeth-Filter von **30,80 auf 21,43 ms**. Die beiden Pixelpuffer belegen ohne vertikale Spiegelung zusammen nur noch rund 16 statt 32 MiB. Die synchrone Paeth-Dekodierung überschreitet das Budget. Browser-Frames und GPU-Upload sind in diesen Zahlen nicht enthalten.

[Große PNGs in Teilschritten](Documentation/Engine-Core/Texture-Loader-Slices-2026-12.md) · Bei 2 ms Budget sank der Median des längsten Pump-Aufrufs unter Windows ohne Threads bei 2.048² RGBA mit Paeth von **16,90 auf 2,72 ms** (5 → 12 Aufrufe, insgesamt 22,98 → 23,30 ms). Bei unkomprimierten Deflate-Blöcken sank er durch Dekodierung, gestückeltes Lesen und Zusammenfügen der Bilddaten von **10,68 über 7,89 und 2,49 auf 2,43 ms**. In WebAssembly unter Node sank das längste Paeth-Intervall von **24,48 auf 2,10 ms**. Die synchrone Dekodierung dauerte bei Paeth und wechselnden Filtern 1,32 bzw. 0,99 ms länger.

[Einzelne große Szenen ohne Threads](Documentation/Engine-Core/Single-Scene-Preparation-2026-12.md) · Bei 5.000 Entities mit verschachtelten Skriptfeldern sank der Median des längsten Aufrufs in 13 Windows-Vergleichspaaren für JSON von **59,85 auf 2,31 ms**, für Binärdaten von **33,36 auf 2,16 ms**. Die 55.001 Verweise ergaben 169 unterschiedliche IDs. Bis zur Ladebereitschaft brauchte JSON 59 → 35 Aufrufe, der Abbruch danach 1 → 5 (längster Aufruf 9,20 → 2,07 ms). Bei 12.000 einfacheren Entities stieg die Zahl der Aufrufe für JSON von 15 auf 23. In WebAssembly unter Node sank das längste reine JSON-Parseintervall bei 5.000 Entities von 22,02 auf 2,12 ms.

[Große Prefabs und fehlerhafte Dateien](Documentation/Engine-Core/Threadless-Prefabs-2026-12.md) · Bei 2 ms Budget sank der Median des längsten Aufrufs im Windows-Lader ohne Threads für ein Prefab mit 5.000 Entities von **64,18 auf 2,35 ms**, mit geladenem Prefab von **10,76 auf 2,06 ms**. Bei einer fehlerhaften Szene sank er von **11,13 auf 2,32 ms**. Die Fehlermeldung traf nach 62,78 statt 52,10 ms ein. In Chrome mit Wasm und vorliegenden Bytes sank die längste Unterbrechung für Parsen und Verweissuche von **43,15 auf 2,23 ms**. Mit einem Aufruf pro Animationsframe stieg die Dauer bis zum Abschluss von **43,17 auf 140,68 ms**.

[Eine Entity mit 25.000 Skripteinträgen](Documentation/Engine-Core/Nested-Scene-Data-2026-12.md) · Bei 2 ms Budget sank der Median des längsten Aufrufs unter Windows ohne Threads für JSON von **32,58 auf 2,41 ms**, für Binärdaten von **14,32 auf 2,17 ms**. Die Verweissuche im geladenen JSON-Prefab sank von **6,88 auf 2,14 ms** je längstem Aufruf. Bei einer fehlerhaften JSON-Szene verkürzte das schrittweise Aufräumen den längsten Aufruf nach den anderen Änderungen von **6,77 auf 2,45 ms**. In Chrome mit Wasm und vorliegenden JSON-Daten sank der längste Abstand zwischen Animationsframes von **32,70 auf 7,00 ms**. Bei einem Aufruf pro Frame stieg die Gesamtdauer von **41,97 auf 119,18 ms**.

- [ ] Web ohne Threads mit und ohne C# prüfen. Bei vorliegenden Bytes Pumpen, p99 des Frames, Zeit bis `Ready` und Abbruch für 500 kleine Texturen, eine große Textur, eine große Szene, viele Szenendateien sowie breite und tiefe Prefab-Strukturen messen. Fortschritt und identische Szene prüfen.
- [ ] Restliche Überschreitungen bei GPU-Allokation und Upload, Bundle-Zugriff sowie Fallback-Dekodierung messen. Mehrkosten der synchronen Web-Dekodierung prüfen.
- [ ] Im vollständigen Web-Player große Entities in JSON und im Binärformat, verschachtelte Prefabs, ungültige Daten und den Abbruch während des Einlesens prüfen. Bei einem Aufruf pro Frame die Wartezeit des nächsten Auftrags und die Zeit bis zur ersten bedienbaren Ansicht messen. Verbleibende Überschreitungen bei langen Zeichenketten, Speicherreservierungen und dem Ersetzen großer doppelter JSON-Werte untersuchen.

<a id="task-perf-28"></a>

### PERF-28 – Ersten Einsatz neuer WebGPU-Pipelines auf Aussetzer prüfen

**Komplexität:** K3 · **Priorität:** P2 · **Status:** offen · **Beleg:** Codebefund · WebGPU im Browser

In `Funke-Engine/src/Graphics/Backend/PipelineBatch.cpp` liefert `IsSupported` auf Web `false`. `Renderer3DPipelines.cpp` überspringt damit `PrepareFramePipelines`, die direkten Erzeugungsaufrufe bleiben. Auch `PipelineDiskCache::Initialize` ist dort aus. Browser und Treiber können eigene Caches nutzen oder Arbeit bis zum ersten Draw verschieben.

- [ ] Kalt und warm erstmals Materialvarianten, Schatten und Bildschirmeffekte aktivieren. Pipeline-Erzeugungen, Zeit bis zur ersten Verwendung, Browser-Long-Tasks und Frame-Spitzen getrennt messen. Gezieltes Vorbereiten nur bei nachweisbarem Gewinn testen, Startzeit und korrekten ersten Frame mitprüfen.

**Voraussetzungen und Abhängigkeiten:** WebGPU-fähiger Browser, reproduzierbarer Profilzustand und identische Grafikeinstellungen.

<a id="task-perf-29"></a>

### PERF-29 – APK-Update und Zeit bis zum ersten Bild auf Android prüfen

**Komplexität:** K3 · **Priorität:** P1 · **Status:** teilweise erledigt · **Beleg:** [Pixel 9a mit Android 17](Documentation/Engine-Core/Platform-Loading-Measurements-2026-12.md#android-payload)

Mit einem 128-KiB-Puffer sank der Spitzen-RSS beim Entpacken eines synthetischen 64-MiB-Bundles von 189,87 auf 62,05 MiB. Die Extraktion dauerte beim Erststart 120,84 statt 276,32 ms und bei einem geänderten Manifest 134,72 statt 246,86 ms. Der Test nutzte zwei Manifeste in einer APK. Unveränderte Installationen lesen weiterhin nur das Manifest.

- [ ] Im Player mit zwei APK-Versionen die Zeit bis zum ersten Bild, Spitzen-PSS und geschriebene Bytes messen. Auch bei einer kleinen Änderung wird das ganze Bundle ersetzt. Abbruch und vollen Gerätespeicher mit anschließendem Neustart prüfen.

**Voraussetzungen und Abhängigkeiten:** Physisches Android-Gerät mit begrenztem RAM und zwei APK-Versionen derselben App. Die Fehlerfälle anhand der [Android-Installation](Documentation/Editor/Building-and-Shipping.md#android-payload-installation) prüfen.

<a id="task-perf-30"></a>

### PERF-30 – Dichte 2D-Beleuchtung auf dem Pixel 9a wieder interaktiv machen

**Komplexität:** K3 · **Priorität:** P1 · **Status:** offen · **Beleg:** Bestandsmessung · Restpunkt GFX-009

[Android-Messreihe](Documentation/Editor/Performance-Load-Scenes-2026-12.md#android-pixel-9a) auf dem Pixel 9a mit Vulkan bei 2424 × 1080. Erreicht jedes Licht jeden Schattenwerfer, benötigt Variante B bei 8 × 64 **91,96–92,01 ms**, bei 32 × 64 **385,59–386,97 ms** pro Frame. Bei räumlicher Trennung sind es für 32 × 64 nur 11,24–11,28 ms. Die Werte sind ganze Frames, je zwei vollständige Läufe pro Variante. Die geplante Serie brach wegen USB-Ausfällen ab.

- [ ] Aktuelle Paketversion mit `sparse` und `dense` sowie ohne Beleuchtung abwechselnd messen, Temperatur und Auflösung binden. Kosten der Licht- und Schattenberechnung isolieren. Kandidaten gegen ein vorab festgelegtes Framebudget und Referenzbilder prüfen. Eine reduzierte Auflösung nur als getrennte Qualitätsoption auswerten. Web und iOS separat nachmessen.

**Voraussetzungen und Abhängigkeiten:** Externes Paket `Funke.Lighting2D`, dessen `Examples/create_showcase.py --bench` und echte Zielgeräte.

<a id="task-perf-31"></a>

### PERF-31 – Hohe Kosten für das gleichzeitige Versetzen vieler 2D-Körper aufklären

**Komplexität:** K3 · **Priorität:** P1 · **Status:** teilweise erledigt · **Beleg:** Bestandsmessung auf macOS · lokale Windows-Probe

Auf dem [M5 Pro](Documentation/Engine-Core/Mac-M5-Pro-Measurements.md) kostete `physics-2d-sync-2048-changed-100` am 10.12. **7,686 ms** im Median und 8,751 ms p95. Der gewöhnliche Simulationsschritt mit bewegten Körpern lag bei rund 0,11 ms. Im lokalen Windows-Test lagen die Mediane bei 0 / 1 / 100 % versetzten Körpern bei **0,074 / 0,053 / 0,970 ms**. Die Builds unterscheiden sich. Der Test umfasst Transformänderungen und Editor-Abgleich, keine vollständigen Frames.

[Windows-Profil mit 2.048 Körpern](Documentation/Engine-Core/Physics-and-Asset-Queries-2026-12.md#box2d-profile) · Bei 0 / 1 / 100 % Positionsänderungen **0,048 / 0,054 / 0,706 ms**. Im dritten Durchlauf entfielen im Mittel 0,586 von 0,667 ms Abgleich auf die Schleife mit `SetTransform`.

[Gruppentransformationen unter Windows](Documentation/Engine-Core/Compound-Physics-2026-12.md) · Bei 1.024 Boxen an einem gemeinsamen Körper sank die Zeit pro Verschiebung der Kinder von **25,97 auf 0,75 ms**, beim Skalieren von **26,02 auf 0,74 ms**. Das Aktivieren von Compound Children dauerte **2,54 statt 53,44 ms**, das Deaktivieren **2,04 statt 14,76 ms**. 2.048 unabhängige Körper blieben bei rund **0,72 ms**. Gemessen wurde der Abgleich ohne Rendering.

[Besitzerwechsel unter Windows](Documentation/Engine-Core/Compound-Ownership-2026-12.md#ownership-changes) · Bei expliziter Masse dauerte der Wechsel von 1.024 Boxen zwischen zwei Körpern **65,98 → 1,56 ms**, das Zusammenführen **54,86 → 1,54 ms**, das Trennen **14,76 → 1,51 ms**. Bei 512 Boxen zwischen rotierenden Körpern **17,09 → 10,24 ms**. Die erfassten Zustände stimmten in 12.240 Messungen überein. Bei den [Kontrollmessungen](Documentation/Engine-Core/Compound-Ownership-2026-12.md#independent-bodies) mit 2.048 unabhängigen Körpern blieb der Simulationsschritt ohne feste CPU-Zuweisung uneinheitlich.

- [ ] Auf Apple Silicon und Windows mit demselben Quellstand `--case-prefix physics-2d-` vergleichen. Für unabhängige Körper `SyncWithTransform`, `SetTransform` und Box2D intern getrennt messen. [PERF-17](#task-perf-17) betrifft abgeschaltete Körper.
- [ ] Gruppentransformationen im laufenden Editor mit Kontakten und schlafenden Körpern bestätigen. Beim Verschieben von 512 Kindern relativ zu einem rotierenden Körper bleiben 6,63 ms für den Abgleich. Die Kosten pro Schwerpunktänderung aufschlüsseln.
- [ ] [Kontrollmessungen](Documentation/Engine-Core/Compound-Physics-2026-12.md#independent-bodies-and-controls) aufklären. Bei fester CPU-Zuordnung kosteten 2.048 Raycasts 0,403 → 0,434 ms und der Simulationsschritt mit 2.048 bewegten Körpern 0,250 → 0,272 ms. Ohne feste Zuordnung schwankte der Unterschied beim Simulationsschritt.

**Voraussetzungen und Abhängigkeiten:** Release auf Apple Silicon und Windows, identische Box2D-Konfiguration.

<a id="task-perf-32"></a>

### PERF-32 – Leerlaufkosten und Reaktionszeit der Dateiüberwachung prüfen

**Komplexität:** K3 · **Priorität:** P2 · **Status:** offen · **Beleg:** Codebefund · Linux, macOS und Windows-Ersatzpfad

`Funke-Engine/src/Serialization/FileWatcher.cpp` nutzt native Benachrichtigungen nur auf Windows. `WorkerMain` erstellt sonst wiederholt vollständige Snapshots, bei Ruhe mit bis zu fünf Sekunden Wartezeit. `Funke-UIEditor/src/ProjectPanel.cpp` beobachtet denselben Assetbaum für Lokalisierung und allgemeine Änderungen getrennt.

- [ ] Bei 1.000 / 50.000 Dateien zwei Minuten Leerlauf, eine Änderung nach Ruhe und einen Import messen. Verzeichnisbesuche, CPU, Aufweckvorgänge und Zeit bis zum Reload erfassen. Gemeinsamen Snapshot oder native Ereignisse mit Wiederherstellung nach Überlauf prüfen. Lokalisierung muss während Play aktualisieren, andere Änderungen dürfen bis Stop warten.

**Voraussetzungen und Abhängigkeiten:** Je ein Linux- und macOS-Host, Windows mit und ohne nativen Watcher als Kontrolle.

<a id="task-perf-33"></a>

### PERF-33 – Vorschauaufträge und Eingabelatenz nach Assetänderungen prüfen

**Komplexität:** K3 · **Priorität:** P1 · **Status:** teilweise erledigt

[Projektfenster unter Windows](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md#project-panel) · `ReloadAssets` behält den Baum, wenn alle betroffenen Elternordner bekannt und noch vorhanden sind. Bei 10.000 Dateien sank die Zeit für den Austausch einer Textur von **25,22 auf 0,58 ms**. Ordnerumbenennung und Import in einen neuen Ordner lösten weiterhin den nötigen Aufbau aus. Die Baumprüfung im Editor bestand, die Zeit dieser beiden Fälle änderte sich nicht eindeutig.

[Vorschauaufträge unter Windows](Documentation/Engine-Core/Scene-Preparation-and-Editor-Previews-2026-12.md#project-preview-jobs) · Nach einer WAV-Änderung sanken die Renderaufträge von **24 auf 0**, die Vorschauzeit über 18 Frames von **31,75 auf 0,26 ms**. Bei einer verknüpften PNG-Datei wurden noch ein betroffenes Modell und alle zwölf Prefabs gerendert. Manuelles Aktualisieren erneuert weiterhin alle Vorschauen.

[Abhängigkeiten der Prefab-Vorschauen](Documentation/Engine-Core/Texture-Decoding-and-Preview-Dependencies-2026-12.md#prefab-preview-dependencies) · Bei zwölf Prefabs und zwölf Modellen sank die Vorschauzeit über 18 Frames nach Änderung eines Basis-Prefabs von **17,24 auf 3,59 ms**, bei einem OBJ von **20,11 auf 4,42 ms**. Das Basis-Prefab und seine Variante bzw. das Modell und das betroffene Prefab wurden aktualisiert. Der teuerste einzelne Aufruf blieb ähnlich lang.

[Vorschauen für Texturen, Materialien und verknüpfte Prefabs](Documentation/Engine-Core/Project-Preview-Dependencies-2026-12.md) · Bei 32 angeforderten Kacheln unter Windows sank die Vorschauzeit über 24 Updates für eine verknüpfte PNG-Datei von **35,61 auf 10,86 ms** (21 auf 5 Aufträge), für ein Material mit einem Prefab von **32,59 auf 4,29 ms** (20 auf 2). Bei einer gleichnamigen Datei in einem anderen Ordner entfielen alle sechs Aufträge. Varianten und verschachtelte Instanzen wurden aktualisiert. Der nächste Update-Aufruf folgte weiterhin nach rund 7,3 ms. Manuelles Aktualisieren kostete über 24 Updates rund 2–3 ms mehr.

[Projektbaum und Dateiliste unter Windows](Documentation/Engine-Core/Project-Folder-Refresh-2026-12.md) · Bei 1.109 Knoten sank der erste Baumaufbau von **171,95 auf 28,92 ms**, das vollständige Aktualisieren von **145,45 auf 25,85 ms**. Die Dateiliste mit 1.024 PNGs und bereits gelesenen Metadaten benötigte **42,67 → 2,97 ms**. Bei 10.000 Dateien im offenen Ordner dauerte die Verarbeitung einer gemeldeten Markdown-Änderung **32,37 → 22,08 ms**, bis zum nächsten Update **33,55 → 23,35 ms**. Reihenfolge, Auswahl, aufgeklappter Zweig und leere Ordner blieben erhalten.

[Suche und Dateiänderungen im Projektfenster](Documentation/Engine-Core/Project-Search-Refresh-2026-12.md) · Bei 1.000 PNG-Treffern sank die Zeit bis zur aktualisierten Liste nach einer Markdown-Meldung von **118,46 auf 12,49 ms**, bei einer neuen Suche von **62,18 auf 12,55 ms**. Mit 10.000 Einträgen im offenen Ordner dauerte die Verarbeitung einer Markdown-Meldung aus einem anderen Ordner **22,75 → 0,53 ms**, eine lokale Metadatenänderung **21,86 → 17,49 ms**. Die periodische Prüfung bei 1.024 PNGs benötigte in der Wiederholung jeweils 1,14 ms. Sieben Vergleichspaare unter Windows, ohne Ereigniszustellung und tatsächliche Bildausgabe.

[Suche, Baum und Dateiliste unter Windows](Documentation/Engine-Core/Project-Panel-Search-and-Listings-2026-12.md#results) · Bei einem einzelnen Treffer sank die Zeit bis zur Ergebnisliste von **72,75 auf 34,46 ms**, davon **66,91 → 28,53 ms** im Hintergrund. Vollständiges Aktualisieren dauerte **29,19 → 20,07 ms**, eine lokale Metadatenmeldung bei 10.000 Einträgen **20,08 → 13,44 ms**. Dabei überschritten 4 statt 28 von 28 Aufrufen die Grenze von 16,67 ms. Die Reihenfolge blieb bei allen 2.904 Aufrufen erhalten.

- [ ] Latenz bis zur tatsächlichen Anzeige und Verteilung der periodischen Prüfungen über längere Sitzungen messen. Vollständiges Aktualisieren und der Neuaufbau von 10.000 Kacheln (17,61 ms) überschreiten weiter das Framebudget. Kalte Metadaten, Bildinhalte nach Änderungen, fehlende Verknüpfungen, Änderungen während eines laufenden Suchauftrags und andere Plattformen prüfen. Zustellung der Ereignisse separat unter [PERF-32](#task-perf-32) messen.

<a id="task-perf-34"></a>

### PERF-34 – Prüfaufwand vor Play bei unverändertem C#-Projekt messen

**Komplexität:** K3 · **Priorität:** P2 · **Status:** offen · **Beleg:** Codebefund · Desktop

`Funke-Launcher/src/Systems/LauncherLayerLaunch.cpp` ruft vor der Entscheidung über `dotnet build` immer `ScriptBuildStamp::Inputs` auf, wenn C# samt Projektdatei vorhanden ist. Bei unterstützten Projekten durchsucht `Funke-Tooling/src/Project/ScriptBuildStamp.hpp` Assets und Paket-Binärdateien. `PackageBuildCache::Inventory::Tree` erfasst im Paketbaum auch reguläre Nicht-Code-Dateien außerhalb von `.git`. `Store` prüft nach dem Build erneut.

- [ ] Kleines und großes Projekt bei gleich vielen Skripten mit 100 / 20.000 Paketdateien vergleichen. Play bis zum ersten Bild, Dateianzahl und Zeiten für `Inputs`, `Outputs`, Paketprüfung und Build trennen. Im warmen Fall das Überspringen des Builds im Log belegen. Änderungen an Skripten, SDK, Defines, Paketreferenzen sowie parallele Änderungen müssen weiter zum korrekten Neubau führen.

**Voraussetzungen und Abhängigkeiten:** Unterstütztes C#-Projekt mit gültigem Build-Stamp, Windows sowie mindestens ein weiterer Desktop-Host.

<a id="task-perf-35"></a>

### PERF-35 – Zwischenkopien beim Erstellen großer Asset-Bundles reduzieren

**Komplexität:** K3 · **Priorität:** P2 · **Status:** offen · **Beleg:** Codebefund · lokale und plattformspezifische Exporte mit `BundleAssets`

`Funke-EditorCore/src/Build/GameBuilder.cpp` optimiert die bereitgestellten Dateien und kopiert eingebaute Assets. `FinishStaging` ruft `BundleStagedAssets` auf, das beide Bäume erneut durchläuft, über `AssetBundle::Write` einliest und anschließend die gebündelten Einzeldateien entfernt. `StreamingAssets` bleibt getrennt.

- [ ] Kalt und inkrementell ein Projekt mit vielen kleinen Dateien und eines mit großen Medien exportieren. Staging, Konvertierung, Kompression, Aufräumen, Spitzenplatz und tatsächlich gelesene bzw. geschriebene Bytes messen. Unveränderte Eingaben direkt oder aus einem geprüften Snapshot bündeln, sofern messbar schneller. Dateiliste, Overrides, Metadaten, Prüfsummen, lose Streaming-Dateien, Abbruch und konsistenten Export bei parallelen Änderungen testen.

**Voraussetzungen und Abhängigkeiten:** Identische Profile für Editor und CLI. Plattform-Builder und Signierung zeitlich getrennt ausweisen.

<a id="task-perf-36"></a>

### PERF-36 – CPU-Konvertierung und Texturübertragung pro Videobild messen

**Komplexität:** K3 · **Priorität:** P2 · **Status:** offen · **Beleg:** Codebefund · Windows, Android, iOS und visionOS-Vorschau

`Funke-Engine/src/Video/VideoDecoderWindows.cpp` (`CopyFrame`), `VideoDecoderAndroid.cpp` (`ConvertImage`) und `platforms/Funke.Platform.iOS/Native/UIKitVideo.mm` (`ReadVideo`) schreiben dekodierte Pixel in RGBA-Puffer. `VideoPlayers.cpp` überträgt das fällige Bild mit `UpdateRuntimeTexture`. Bei 1920 × 1080 und 60 tatsächlich hochgeladenen Bildern pro Sekunde ergeben sich rechnerisch 474,6 MiB/s allein an RGBA-Nutzdaten.

- [ ] 720p30 und 1080p60 auf jedem unterstützten Decoder vergleichen. CPU-Zeit für Umwandlung, hochgeladene Bytes, verworfene Frames, Warteschlangentiefe und Tonversatz erfassen. Optimierungen mit Farbreferenz, unterschiedlichen Zeilenabständen, Pause, Sprung und Schleife prüfen. Übertragene und vor dem Upload verworfene Bilder getrennt zählen.

**Voraussetzungen und Abhängigkeiten:** Jeweils reale Hardware und identische Clips. visionOS separat mit nativem Projekt prüfen. Bei Sprüngen die [Bildbereitschaft nach dem Positionswechsel](Documentation/Scripting/Scripting.md#video-seeking) prüfen.

<a id="task-perf-37"></a>

### PERF-37 – `AssetManager.FindAll` in den Skriptlaufzeiten nachmessen

**Komplexität:** K3 · **Priorität:** P2 · **Status:** teilweise erledigt · Script-Laufzeit

[Gemeinsame native Bindung unter Windows](Documentation/Engine-Core/Physics-and-Asset-Queries-2026-12.md#script-findall) · Bei 10.000 Einträgen und 5.000 Materialreferenzen nach Ablauf der Pfadgültigkeit **277,98 → 11,38 ms**, bei direkter Wiederholung **294,33 → 2,55 ms**. Größenabfrage und Kopie teilen sich die Suche. Gruppen von Dateien im selben Verzeichnis werden gemeinsam geprüft. Tests decken Sortierung, Präfix, Typfilter, Änderungen zwischen Aufrufen, kurze Puffer und gelöschte Dateien ab.

- [ ] Mit 0 / 100 / 5.000 Treffern direkt aus C# und Bolt messen. Allokationen, JSON-Verarbeitung und Dekodierung von Texturen oder DataAssets getrennt ausweisen. Selten belegte Verzeichnisse und gebündelte Assets einbeziehen.

**Voraussetzungen und Abhängigkeiten:** Desktop sowie C# in Web und Android. Interpreter und `precompileScripts` gemäß [QAL-021](#task-qal-021) getrennt ausweisen.

<a id="task-perf-38"></a>

### PERF-38 – Blockierende Initialisierung der Startszene aufschlüsseln

**Komplexität:** K3 · **Priorität:** P1 · **Status:** teilweise erledigt · **Beleg:** [Windows Release, D3D12](Documentation/Engine-Core/Startup-and-Prefab-Measurements-2026-12.md#startup-scenes)

Mit 10.501 Assets ohne Registry-Snapshot sank die Zeit vom Prozessstart bis zum ersten vollständigen Szenenframe durch parallele Metadatenlesevorgänge im Player von **861 auf 569 ms**, im Editor von **935 auf 688 ms**. Mit vorhandenem Snapshot kein belastbarer Gewinn. Das Bündeln der Mipmap-Berechnung bei 500 Texturen brachte keinen Vorteil und wurde verworfen.

[Texturkosten im Windows-Player](Documentation/Engine-Core/Texture-Decoding-and-Preview-Dependencies-2026-12.md#player-texture-creation) · Bei 500 Texturpfaden und neun Standardtexturen dauerte die Erzeugung einschließlich Pipeline-Abfrage **291,87 ms**, die Übertragung der Basisstufe **7,63 ms**, die Mipmap-Erzeugung **53,06 ms**. CPU-Mipmaps verkürzten die letzte Stufe auf 4,89 ms. In zwei von fünf Paaren dauerte der Start länger, deshalb wurde der Versuch verworfen.

[Skriptkatalog und Startzeit unter Windows](Documentation/Engine-Core/Registry-and-Script-Startup-2026-12.md#startup) · Bei 10.000 Header-Dateien sank die Zeit bis zum ersten vollständigen Frame im Editor von **708 auf 473 ms**, im Player von **378 auf 335 ms**. Der Editor sortierte die Skriptliste dreimal. Dafür benötigte er zusammen 9,73 statt 229,57 ms. Reihenfolge und Anzahl der IDs blieben gleich. Die Messung erfasst die Suche nach Skripten ohne Kompilierung.

[Kleine Szenentexturen unter D3D12](Documentation/Engine-Core/Scene-Texture-Startup-2026-12.md) · Bei 500 unterschiedlichen 16 × 16-PNGs sank die Zahl der GPU-Texturallokationen inklusive neun Standardtexturen von **509 auf 75**. Die Erzeugung im Player dauerte **210,09 → 33,26 ms**. Bis zum ersten abgeschlossenen Frame benötigte der Player **658 → 426 ms**, der Editor **714 → 522 ms**. Bei 1.000 Bildern unterschiedlicher Größe im Player **1.029 → 663 ms**. Ein einzelnes Bild und 500 Verweise auf dasselbe Bild blieben innerhalb weniger Millisekunden. Die Messung umfasst die synchrone Initialisierung ohne Splash und Spielskripte.

[Registry beim Szenenstart unter Windows](Documentation/Engine-Core/Registry-Scan-and-Snapshot-2026-12.md#startup) · Bei 100 fehlenden Textur-IDs und 10.501 Assets ohne Spielskripte dauerte es bis zum ersten vollständigen Frame im Player ohne Splash **368 → 327 ms**, im Editor **463 → 413 ms**. Mit Standard-Splash kein belastbarer Gewinn im Player (1.520 → 1.509 ms). Die Messung endet vor der Prüfung der Eingabebereitschaft.

[Erste angenommene Eingabe im Windows-Player](Documentation/Engine-Core/Flat-Registry-Scans-2026-12.md#first-accepted-input) · Bei 100 fehlenden Textur-IDs ohne Snapshot und ohne Splash erkannte der Player den simulierten Tastendruck nach **485,70 → 466,88 ms**, mit zwei logischen CPUs nach **546,75 → 517,31 ms**. Mit Standard-Splash stieg der Median ohne Snapshot von **1.481 auf 1.496 ms**, mit Snapshot von **1.503 auf 1.522 ms**. Der Test lief im Hintergrund ohne Spielskripte.

- [ ] Mit Splash und Skripten den ersten sichtbaren und bedienbaren Frame erfassen. Schrittweises Laden gegen Gesamtdauer prüfen. Größere Bilder, GPU-Speicher bei teilweise freigegebenen Texturschichten sowie andere Backends messen. Lifecycle-Reihenfolge, Fehler und Headless-Start absichern.

**Voraussetzungen und Abhängigkeiten:** Gleiche Szene im Desktop-Player, Browser und auf Android bzw. iOS. [PERF-27](#task-perf-27) betrifft den asynchronen Pfad, [PERF-29](#task-perf-29) die vorgelagerte Extraktion.

<a id="task-perf-39"></a>

### PERF-39 – Trefferprüfung bei großen interaktiven Oberflächen im Frame messen

**Komplexität:** K3 · **Priorität:** P2 · **Status:** offen · **Beleg:** Lokale CPU-Probe · Windows

`extra-hit-5000-mode-0` brauchte **0,590 ms** im Median der drei Durchgänge (0,454–0,591 ms). Die Probe ruft `UIEventSystem::PickInteractable` für 5.000 überlappende Rechtecke auf. In `Funke-Engine/src/Systems/UIEventSystem.cpp` baut die Ereignisverarbeitung die Zeichenreihenfolge beim ersten benötigten Treffer des Aufrufs auf und nutzt sie für weitere Zeiger desselben Aufrufs.

- [ ] `--extended --case-prefix extra-hit-` mit Spielmenü und Scrollliste abgleichen. `UIEvent.DrawOrder`, `UIEvent.HitTest` und Frame-p95 mit ruhendem und bewegtem Zeiger sowie mehreren gleichzeitigen Berührungen erfassen. Nur bei relevantem Anteil Reihenfolge wiederverwenden. Sichtbarkeit, Sortierung, Clipping, Welt-UI, Popup-Vorrang und Berührungsziele prüfen.

**Voraussetzungen und Abhängigkeiten:** Release-Player auf Desktop und Touch-Gerät. Diese Probe betrifft das eingebaute UI-System. Für die Paket-Widgets gibt es [separate Auswahlmessungen](Documentation/Engine-Core/Loading-and-Tools-Measurements-2026-12.md#large-selections-in-funkeui).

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

**Stand 24.12.2026:** [Web-AOT mit `precompileScripts`](Documentation/Scripting/Mono-Interpreter-Measurements-2026-12.md#ahead-of-time-compilation-on-the-web) lief in Chrome in vier Durchgängen je Variante. Ein `OnUpdate` mit Transform-Zugriff kostete pro Entity im Interpreter 0,97 µs und vorkompiliert 0,39 µs. Bei den noch offenen Browsermessungen beide Varianten und deren Downloadgrößen getrennt ausweisen. iOS verwendet weiter den Interpreter.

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

<a id="task-qal-051"></a>

### QAL-051 – Web: Bildvergleich für 2D, 3D und Nachbearbeitung über Browser hinweg aufbauen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Prüfauftrag

**Abhängigkeiten:** Desktop-Referenz, weitere Browser-Engine mit WebGPU und mobiles Testgerät

Der [automatische Bildvergleich](Documentation/Engine-Core/Web-Rendering.md#automated-image-comparisons) deckt Compute, Sprites, Himmel, Glas, Wasser, Lichtsonden und die animierte 3D-Szene ab. Die fünf auffälligen Pixel unter SwiftShader mit MSAA4x liegen an zwei Modellkanten. Drei davon verschwanden beim Abschalten der CPU-Partikel. Die bisherigen Windows-Tests mit Firefox und WebKit lieferten keinen nutzbaren WebGPU-Adapter.

- [ ] Die Tests um Text und UI, Kameratexturen, Tiefenkanten, Farbpalette, bewegten Palettennebel und Schatten bei Größenwechsel erweitern. Mit festen Zeitschritten, Kamera und Licht auch Desktop-Referenzen vergleichen.
- [ ] Für FXAA, HDR und Bloom, AO und indirektes Licht, volumetrischen Kameranebel sowie Bildschirmreflexionen passende Bildbereiche und Toleranzen festlegen. Bei SSR Perspektive und Orthografie vergleichen. Die vorhandenen Glas- und Wasserszenen um Desktop-Referenzen ergänzen.
- [ ] Auf mindestens einer weiteren Browser-Engine und einem mobilen Gerät prüfen. Hardware- und Softwareadapter getrennt auswerten. Fehlende Kombinationen offen ausweisen.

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

