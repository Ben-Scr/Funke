# Funke – offene Aufgaben nach Komplexität

Stand 22. Dezember 2026. **64 offene Aufgaben.** Bewertet wird die verbleibende Arbeit einschließlich ihrer Abnahme. Innerhalb jeder Stufe sind die IDs aufsteigend sortiert. P0–P3 geben die Dringlichkeit an. Abhängigkeiten und benötigte Geräte stehen beim Auftrag.

| Komplexität | Maßstab |
| --- | --- |
| K1 · Gering | Eine vorhandene Funktion oder einen vorbereiteten Prüfpfad mit klarem Sollwert abnehmen. |
| K2 · Mittel | Eine abgegrenzte Änderung oder einen durchgängigen Ablauf mit überschaubaren Schnittstellen und Fehlerfällen prüfen. |
| K3 · Hoch | Mehrere Systeme, Artefakte oder Zielumgebungen integrieren oder Messungen mit kontrollierten Vergleichsbedingungen auswerten. |
| K4 · Sehr hoch | Einen neuen systemübergreifenden Vertrag entwerfen, etwa für ABI, Nebenläufigkeit, Rendering, Netzwerkzustand oder Datenmigration, und seine Wechselwirkungen absichern. |

## Aufgabenübersicht

### K2 · Mittel (4 offen, 21 insgesamt)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [EDT-030](#task-edt-030) | Game UI und Text | Font-Fallbacks auf weiteren Zielplattformen im Editor und Export prüfen |
| [EDT-045](#task-edt-045) | Scripting | iOS-Exporte ohne C# vom Mono-Runtime befreien |
| [EDT-051](#task-edt-051) | Editor | Recovery-Dialog nur tatsächlich gesicherte Szenen melden lassen (erledigt 16.12.2026) |
| [EDT-053](#task-edt-053) | Scripting | `Graph`-Standardkurve als Rampe anlegen und das Tangentenformat dokumentieren (erledigt 17.12.2026) |
| [EDT-054](#task-edt-054) | Scripting | Kleine Asymmetrien der C#-API beheben (PlayerPrefs, Winkelumrechnung, Einheit der 2D-Winkelgeschwindigkeit) (erledigt 17.12.2026) |
| [EDT-055](#task-edt-055) | Scripting | Zahlen in Script-Logs unabhängig von der Systemsprache formatieren (erledigt 17.12.2026) |
| [EDT-056](#task-edt-056) | Assets und Szenen | Standardwerte der Physik-Layer nicht vollständig in `project.json` schreiben (erledigt 17.12.2026) |
| [EDT-057](#task-edt-057) | Editor | Eigene benannte Seitenverhältnisse anlegen und vorhandene mit Beschreibung anzeigen (erledigt 22.12.2026) |
| [EDT-058](#task-edt-058) | Game UI und Text | Veraltetes natives Funke.UI-Paket nach einem Engine-Rebuild selbst neu bauen (erledigt 18.12.2026) |
| [EDT-060](#task-edt-060) | Game UI und Text | Doppelte Widget-IDs in Funke.UI melden und Unteransichten eigene ID-Bereiche geben (erledigt 18.12.2026) |
| [EDT-061](#task-edt-061) | Game UI und Text | Unklare Stellen der Funke.UI-API glätten (Fit-Größe, Segmented-Wert, Live-Werte ohne Rebuild) (erledigt 22.12.2026) |
| [EDT-062](#task-edt-062) | Assets und Szenen | Nicht lesbare Feldwerte in Data Assets mit `funke validate` melden (erledigt 22.12.2026) |
| [EDT-063](#task-edt-063) | Game UI und Text | Doppelte Reaktion auf Aktivierungstasten zwischen UI-Fokus und Spielscript vermeiden (erledigt 22.12.2026) |
| [EDT-064](#task-edt-064) | Agentensteuerung | Generator-Vorlage `funke_kit.py` für 3D-Projekte vervollständigen (erledigt 22.12.2026) |
| [GFX-052](#task-gfx-052) | Physik | Kleine Transformänderungen unabhängig von der Weltposition an Physik und Controller übergeben (erledigt 16.12.2026) |
| [GFX-067](#task-gfx-067) | Rendering 3D | Screen-Space-Reflexionen zur Laufzeit aus C# umschalten (erledigt 22.12.2026) |
| [QAL-030](#task-qal-030) | Dokumentation | Unabhängigen Nutzungsbericht für die geprüften Referenzprojekte einholen |
| [QAL-031](#task-qal-031) | Auslieferung | Vorbereitete Desktop-Beta veröffentlichen und den echten Downloadweg prüfen |
| [QAL-033](#task-qal-033) | Dokumentation | GPU-Dokumentation an den vorhandenen Lavapipe-CI-Nachweis angleichen (erledigt 22.12.2026) |
| [QAL-034](#task-qal-034) | Dokumentation | Kurzweg für sehr kleine Spiele in den Spiele-Skills anbieten (erledigt 17.12.2026) |
| [QAL-035](#task-qal-035) | Auslieferung | Lange Runtime-Bauphase beim Export erklären und den Fortschritt nicht zurückspringen lassen (erledigt 22.12.2026) |

### K3 · Hoch (32 offen, 57 insgesamt)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [ASSET-01](Backlog-Build-Asset-Validation.md#task-asset-01) | Auslieferung | Fehlerdarstellung und Export auf Desktop und Web abnehmen |
| [EDT-010](#task-edt-010) | Scripting | Nativen SDK-, Inspector- und Exportablauf auf sauberer Installation abnehmen |
| [EDT-012](#task-edt-012) | Scripting | Transaktionsgrenzen beim Managed-Assembly-Wechsel überprüfen (erledigt 11.12.2026) |
| [EDT-041](#task-edt-041) | Editor | Drag-and-drop von Assets zu externen Anwendungen auf Linux und macOS ergänzen |
| [EDT-043](#task-edt-043) | Game UI und Text | Glyphen-Vorwärmung und Erstbenutzung auf der GPU messen (erledigt 13.12.2026) |
| [EDT-046](#task-edt-046) | Scripting | ScriptEngine in C#-Host und sprachneutrale Fassade trennen |
| [EDT-047](#task-edt-047) | Scripting | C#- und Bolt-Host als versionsgebundene Engine-Pakete ausliefern |
| [EDT-048](#task-edt-048) | Scripting | World-Writes über Transform-Referenzen unter Parents korrigieren (C# und Bolt) (erledigt 16.12.2026) |
| [EDT-049](#task-edt-049) | Scripting | Dauerhaften Fehlerzustand für native Script-Attachments einführen (erledigt 16.12.2026) |
| [EDT-050](#task-edt-050) | Scripting | Optionalen Zustandstransfer für natives Hot Reload anbieten |
| [EDT-052](#task-edt-052) | Editor | Asset-Historie mit Größenbudget und ohne Blockieren des Editors ausführen |
| [EDT-059](#task-edt-059) | Game UI und Text | Mehrere Funke.UI-Bildschirmebenen pro Szene erlauben und den Mount-Fehler erklären (erledigt 18.12.2026) |
| [GFX-009](#task-gfx-009) | Beleuchtung 2D | Fullscreen-Lichtschleifen auf Zielgeräten vermessen und den größten Engpass reduzieren (erledigt 11.12.2026) |
| [GFX-010](#task-gfx-010) | Beleuchtung 2D | Polygonale 2D-Schattenwerfer ergänzen (erledigt 13.12.2026) |
| [GFX-011](#task-gfx-011) | Beleuchtung 2D | Weiche Schatten als optionale Qualitätsstufe implementieren |
| [GFX-012](#task-gfx-012) | Beleuchtung 2D | Normalmaps in den 2D-Beleuchtungspfad integrieren |
| [GFX-013](#task-gfx-013) | Beleuchtung 2D | Lichtmasken und selbstleuchtende Ausschlüsse für 2D einführen |
| [GFX-028](#task-gfx-028) | Physik | Weitere Box2D-Jointtypen als klar abgegrenzte Komponenten exponieren (erledigt 13.12.2026) |
| [GFX-032](#task-gfx-032) | Physik | Fixed-, Hinge- und Distance-Joints für 3D exponieren (erledigt 13.12.2026) |
| [GFX-040](#task-gfx-040) | Partikel und VFX | Beleuchtete und depth-weiche 3D-Billboard-Partikel ergänzen (erledigt 13.12.2026) |
| [GFX-041](#task-gfx-041) | Partikel und VFX | Stretched-Billboards und Mesh-Partikel als explizite Rendermodi ergänzen (erledigt 14.12.2026) |
| [GFX-048](#task-gfx-048) | Rendering 3D | glTF-Szenenstruktur, Kameras und unterstützte Lichter optional als Prefab importieren (erledigt 14.12.2026) |
| [GFX-050](#task-gfx-050) | Shader und Postprocessing | Picking bei Vertex-Displacement präzisieren und die Bounds-Approximation sichtbar machen (erledigt 13.12.2026) |
| [GFX-051](#task-gfx-051) | Shader und Postprocessing | Vier feste Custom-Effect-Slots zu einer validierten geordneten Effektliste erweitern (erledigt 14.12.2026) |
| [GFX-054](#task-gfx-054) | Animation | Animationsbindungen gegen Umbenennen und gleichnamige Kinder absichern |
| [INP-007](#task-inp-007) | Input | Stabile Controllerzuordnung und Join-on-Press ergänzen |
| [INP-009](#task-inp-009) | Input | Visuellen Action-Map-Editor mit Rebindingvorschau bauen |
| [MEM-003](#task-mem-003) | Architektur und Speicher | Speicherdiagnostik auf Linux und macOS als verifizierten Weg anbieten |
| [MEM-004](#task-mem-004) | Architektur und Speicher | Beabsichtigte Allocator-Retention von wachsenden Leaks unterscheiden (erledigt 14.12.2026) |
| [NET-011](#task-net-011) | Networking | Relay-Anbindung als austauschbaren Verbindungsweg vorbereiten |
| [PERF-15](#task-perf-15) | Performance | Native Allokationen den gemessenen Frames zuordnen (erledigt 13.12.2026) |
| [PERF-16](#task-perf-16) | Performance | Regressionsschwellen auf kontrollierter CPU-/GPU-Hardware kalibrieren |
| [PM-24](#task-pm-24) | Physik | Physikmodulvarianten auf Geräten und im Release-SDK abnehmen |
| [PRF-002](#task-prf-002) | Performance | Drei reproduzierbare Lastszenen und einen belastbaren Ausgangswert erzeugen (erledigt 11.12.2026) |
| [PRF-005](#task-prf-005) | Performance | Langzeittest für Szenen, Hot Reload und Ressourcenfreigabe einrichten |
| [GFX-055](#task-gfx-055) | Shader und Postprocessing | Szenenfarbe und Szenentiefe in Shadern transparenter Oberflächen lesbar machen |
| [GFX-058](#task-gfx-058) | Beleuchtung 3D | Ambient Occlusion als Qualitätsstufe in den 3D-Renderer aufnehmen |
| [GFX-060](#task-gfx-060) | Shader und Postprocessing | Shaderwerte je Renderer und UI-Bild ohne eigene Materialdatei setzen |
| [GFX-061](#task-gfx-061) | Rendering 3D | Körnige und gezackte Screen-Space-Reflexionen in Nahansicht untersuchen und glätten |
| [GFX-064](#task-gfx-064) | Beleuchtung 3D | Schattenkanten des Sonnenlichts mit dem Abstand zum Werfer weicher werden lassen (erledigt 22.12.2026) |
| [GFX-065](#task-gfx-065) | Shader und Postprocessing | Volumetrischen Nebel mit Sonnenstrahlen als eingebauten Effekt anbieten (erledigt 22.12.2026) |
| [QAL-008](#task-qal-008) | Plattformen | Desktop-Unterstützung mit einer reproduzierbaren Laufzeitmatrix belegen |
| [QAL-009](#task-qal-009) | Auslieferung | Installierte Editor-/SDK-/Playerabläufe ohne Source-Checkout prüfen |
| [QAL-012](#task-qal-012) | Auslieferung | Vorhandene Release-Signiergates tatsächlich verifizieren |
| [QAL-013](#task-qal-013) | Plattformen | Notarisierung exportierter macOS-Spiele als optionalen Ablauf ergänzen |
| [QAL-014](#task-qal-014) | Plattformen | Android-Export auf echtem arm64-Gerät end-to-end validieren (erledigt) |
| [QAL-016](#task-qal-016) | Plattformen | iOS-Export auf einem physischen Gerät beweisen |
| [QAL-017](#task-qal-017) | Plattformen | iOS-Simulator als getrenntes, tatsächlich baubares Exportziel ergänzen |
| [QAL-018](#task-qal-018) | Plattformen | Echten WebAssembly-Export regelmäßig im Browser testen |
| [QAL-021](#task-qal-021) | Plattformen | Mono-Interpretergrenzen mit Messungen und Kompatibilitätstests quantifizieren |
| [QAL-023](#task-qal-023) | CI und Tests | Exportbelege bis zum tatsächlich ausgeführten Zielartefakt prüfen (erledigt) |
| [QAL-027](#task-qal-027) | Pakete | Gesperrte Git- und lokale Pakete reproduzierbar wiederherstellen (erledigt 14.12.2026) |
| [QAL-028](#task-qal-028) | Pakete | Paketupdate-Rollback und verbleibende Plattformpfade abnehmen |
| [QAL-029](#task-qal-029) | Pakete | Lizenzinventare der tatsächlichen Artefakte und unklare Beispielprojektlizenzen klären |
| [QAL-032](#task-qal-032) | Pakete | Paketzustände geladen, initialisiert und fehlgeschlagen trennen und im Update-Rollback prüfen (erledigt 16.12.2026) |
| [UTL-007](Backlog-CSharp-Utilities.md#task-utl-007) | Scripting | Kamera-Komfort (erledigt 11.12.2026) |
| [WLD-003](#task-wld-003) | Große Welten | Einfaches geometrisches LOD mit Hysterese und Debuganzeige anbieten (erledigt 14.12.2026) |

### K4 · Sehr hoch (21 offen, 33 insgesamt)

| ID | Thema | Aufgabe |
| --- | --- | --- |
| [AIN-006](#task-ain-006) | KI und Navigation | Behavior-Tree-Assets und visuellen Debugger ergänzen |
| [EDT-033](#task-edt-033) | Game UI und Text | Graphemcluster, kombinierende Zeichen und Caret-Bewegung korrekt behandeln (erledigt 13.12.2026) |
| [EDT-034](#task-edt-034) | Game UI und Text | Optionales Rendering von Color-Font-/Emoji-Glyphen ergänzen |
| [EDT-035](#task-edt-035) | Agentensteuerung | Restoration-Vertrag für Paketkomponenten in Editor-Transaktionen einführen (erledigt 11.12.2026) |
| [EDT-036](#task-edt-036) | Agentensteuerung | Dynamische Managed-Komponenten in Transaktionen kontrolliert unterstützen (erledigt 11.12.2026) |
| [EDT-037](#task-edt-037) | Agentensteuerung | Native-Script-Teilbäume für sichere Edit-Batches freischalten (erledigt 11.12.2026) |
| [GFX-003](#task-gfx-003) | Audio | Native Mixer-Busse und eine kleine DSP-Effektkette ergänzen |
| [GFX-018](#task-gfx-018) | Rendering 3D | FBX-Import über klar begrenzten, lizenzierten Importpfad ergänzen |
| [GFX-019](#task-gfx-019) | Rendering 3D | Transparenzgrenzen reproduzieren und einen begrenzten verbesserten Renderpfad anbieten (erledigt 13.12.2026) |
| [GFX-020](#task-gfx-020) | Beleuchtung 3D | Punkt- und Spotlichtschatten mit begrenztem Schattenbudget implementieren (erledigt 13.12.2026) |
| [GFX-022](#task-gfx-022) | Beleuchtung 3D | Environment-Cubemap-Reflexionen mit vorgefilterten Roughness-Stufen ergänzen (erledigt 18.12.2026) |
| [GFX-023](#task-gfx-023) | Kameras | Mehrere Spielansichten und Split Screen mit getrennten Viewzuständen unterstützen (erledigt 14.12.2026) |
| [GFX-031](#task-gfx-031) | Physik | 3D-Character-Controller für einen definierten Basisspieler anbieten (erledigt 11.12.2026) |
| [GFX-038](#task-gfx-038) | Animation | glTF-Morph-Targets einschließlich animierter Gewichte importieren und rendern |
| [GFX-042](#task-gfx-042) | Partikel und VFX | Begrenzte Partikelkollisionen und ereignisbasierte Subemitter einführen |
| [GFX-043](#task-gfx-043) | Partikel und VFX | GPU-Partikelsimulation als zusätzlichen begrenzten Backendpfad bauen |
| [GFX-053](#task-gfx-053) | Physik | Standardmodell für Spielfiguren mit Körper, Trefferzonen und Sensoren anbieten |
| [GFX-056](#task-gfx-056) | Rendering 3D | Reflexionen der Szene: Screen-Space-Reflexionen und planare Spiegelung (erledigt 18.12.2026) |
| [GFX-057](#task-gfx-057) | Shader und Postprocessing | Eigene Compute-Shader mit Storage-Buffern und -Texturen anbieten (erledigt 18.12.2026) |
| [GFX-059](#task-gfx-059) | Beleuchtung 3D | Indirektes Licht (Licht-Bounce) in einem begrenzten Verfahren ergänzen |
| [GFX-062](#task-gfx-062) | Rendering 3D | Lokale Reflection Probes als Rückfall für Screen-Space-Reflexionen anbieten (erledigt 22.12.2026) |
| [GFX-063](#task-gfx-063) | Beleuchtung 3D | Indirektes Licht und Himmelsverdeckung außerhalb des Bildes über ein Irradiance-Volume ergänzen (erledigt 22.12.2026) |
| [GFX-066](#task-gfx-066) | Shader und Postprocessing | Szene bis nach dem Postprocessing in linearem HDR halten und erst danach Tone Mapping anwenden (erledigt 22.12.2026) |
| [NET-007](#task-net-007) | Networking | Interest Management für große Multiplayerwelten ergänzen |
| [NET-012](#task-net-012) | Networking | NAT-Punchthrough mit definiertem Fallback prüfen und integrieren |
| [QAL-015](#task-qal-015) | Plattformen | Android-ABI-Grenzen explizit machen und zusätzliche Architektur gezielt ausbauen |
| [QAL-020](#task-qal-020) | Plattformen | Web-Jobausführung transparent machen und optionalen Threadmodus entwickeln |
| [QAL-022](#task-qal-022) | Plattformen | Optionales Web-Trimming mit nachgewiesener Script-/Reflectionkompatibilität anbieten |
| [QAL-024](#task-qal-024) | Plattformen | Desktop-Crossexport über explizite Zielbuilder statt stiller Hostannahmen ermöglichen |
| [QAL-026](#task-qal-026) | Pakete | Beta-Kompatibilität, ABI und Datenmigration als überprüfbare Releaseverträge definieren (erledigt 22.12.2026) |
| [UTL-008](Backlog-CSharp-Utilities.md#task-utl-008) | Scripting | 3D-Physikabfragen (erledigt 11.12.2026) |
| [WLD-005](#task-wld-005) | Große Welten | Floating Origin konsistent über alle benötigten Subsysteme umsetzen |
| [WLD-006](#task-wld-006) | Große Welten | Gestreamte Szenen in eine gemeinsame Simulations- und Renderwelt einbinden (erledigt 22.12.2026) |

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

<a id="task-edt-051"></a>

### EDT-051 – Recovery-Dialog nur tatsächlich gesicherte Szenen melden lassen

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** durch Test belegt

**Stand 16.12.2026:** `SnapshotDirtyScenes()` liefert ein `SnapshotResult` (gesichert, fehlgeschlagen mit Grund, ältere Kopien, Übersprung im Play-Modus). `DescribeCrashSnapshot` baut daraus den Dialogtext; der Crash-Dialog nennt frisch gesicherte, nur älter gesicherte und verlorene Szenen getrennt und protokolliert dasselbe. Der 30-s-Takt warnt einmal pro Fehlerserie. `m_RecoverySnapshotWritten` bleibt nach einem Absturz immer gesetzt, damit ältere Kopien nicht beim Beenden gelöscht werden. Nachweis: `SceneRecoveryTests.cpp` (gesperrte Temp-Datei → ältere Kopie, Datei statt Ordner → verloren, Play-Modus, keine Änderungen, Textbausteine); Editor-Suite 379/379. Nicht geprüft: der echte Absturzdialog im laufenden Editor. Offen als mögliche Ergänzung: vor Play-Beginn eine frische Kopie schreiben, damit ein Absturz im Play-Modus nicht auf den letzten 30-s-Stand zurückfällt. [Crash recovery](Documentation/Editor/Editor.md#crash-recovery)

**Ausgangslage:** Nach einer unbehandelten Frame-Exception ruft der Editor `SceneRecovery::SnapshotDirtyScenes()` auf und meldet danach, ungespeicherte Änderungen seien erhalten. Die Funktion ist `void`; Fehler bei `create_directories` und `SceneSerializer::SaveToFile` gehen verloren. Der Dialog kann eine Rettung bestätigen, die nicht geschrieben wurde.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Editor/SceneRecovery.cpp` (`SnapshotDirtyScenes`)
- `Funke:Funke-Editor/src/EditorApplication.cpp` (`OnUnhandledFrameException`)
- `Funke:Funke-Editor/src/Systems/ImGuiEditorLayer.cpp` (zweiter Aufrufer)
- `Funke:Tests/Funke-Editor-Tests/src/SceneRecoveryTests.cpp`

**Anweisungen:**

1. Gib pro Szene ein Ergebnis zurück (gesichert, fehlgeschlagen mit Grund, übersprungen).
2. Nenne im Dialog gesicherte und fehlgeschlagene Szenen getrennt; ohne Sicherung keine Erfolgsaussage.
3. Setze `m_RecoverySnapshotWritten` nur, wenn mindestens eine Szene geschrieben wurde.

**Abnahme:**

- [x] Ein Test mit nicht beschreibbarem Recovery-Ordner liefert ein Fehlerergebnis statt Erfolg.
- [x] Der Dialogtext entspricht dem tatsächlichen Ergebnis.

<a id="task-edt-053"></a>

### EDT-053 – `Graph`-Standardkurve als Rampe anlegen und das Tangentenformat dokumentieren

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** durch Test belegt

**Stand 17.12.2026:** `new Graph()` ist in C# und Bolt eine gerade Rampe (0,0) → (1,1) mit Henkeln auf der Geraden; neu `Graph.Constant(value)` für flache Multiplikatoren. Der native `Funke::Curve` (Partikelkurven) bleibt bewusst flach bei 1, dort bedeutet das „keine Änderung“; der Reset-Knopf des Kurveneditors setzt daher weiterhin die flache Kurve. Gespeicherte Werte werden nie ersetzt: Editor-Speicherungen schreiben jedes Script-Feld aus, und Starcatcher sowie Skybreak speichern ihre Kurven explizit. Nur ein Feld ohne gespeicherten Wert (handgeschriebene Datei) startet neu mit der Rampe. Doku: `data-driven.md` → *Curves* (relative Henkel, drei kodierte Beispiele), `funke-script-fields`, `Scripting.md` → Math. Nachweis: xUnit `GraphDefaultTests` (Rampe, Wire-Form, alter flacher Standard lädt flach, `Constant`).

**Ausgangslage:** `Graph.DefaultKeys()` liefert zwei Schlüssel bei y = 1, also eine flache Linie. Ein neues Feld für eine Schwierigkeitskurve hat damit keine Steigung, bis jemand Schlüssel setzt. Die Data-Asset-Kodierung `"px,py,inX,inY,outX,outY;…"` in `data-driven.md` sagt nicht, dass die Tangenten relative Henkel zum Schlüssel sind; das steht nur in `Graph.Evaluate`.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-ScriptCore/Source/Funke/**/Graph.cs` (`DefaultKeys`, `Evaluate`)
- natives Gegenstück `Funke::Curve` (Standardwerte, Inspector)
- `Funke:Skills/funke/game/funke-make-a-game/references/data-driven.md`
- `Funke:Skills/funke/scripting/` (Feldtypen) und `Github-Docs/Documentation` zur `Graph`-Kodierung

**Anweisungen:**

1. Prüfe, ob gespeicherte Szenen, Prefabs und Data Assets einen Standard-`Graph` immer ausschreiben. Nur wenn fehlende Werte nicht auf den neuen Standard fallen, die Standardkurve auf eine lineare Rampe 0 → 1 ändern; sonst eine Migration oder ein explizites Feldattribut vorschlagen und die Entscheidung festhalten.
2. C#-, natives und Inspector-Standardverhalten gleich halten.
3. In `data-driven.md` und der Benutzerdoku ein vollständig kodiertes Beispiel einer Rampe mit Erklärung der relativen Henkel ergänzen.

**Abnahme:**

- [x] Ein Test belegt die Standardkurve und dass ein gespeicherter alter Standard (flach bei 1) unverändert geladen wird.
- [x] Die Doku erklärt das Tangentenformat mit Beispiel; das Skill-Beispiel besteht `Test.ps1 -Suite Skills`.

<a id="task-edt-054"></a>

### EDT-054 – Kleine Asymmetrien der C#-API beheben (PlayerPrefs, Winkelumrechnung, Einheit der 2D-Winkelgeschwindigkeit)

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Pflege/Refactoring · **Belegstatus:** durch Test belegt

**Stand 17.12.2026:** `PlayerPrefs.SetInt(string, int)` und `SetLong(string, long)` (C# und Bolt); das alte `SetInt(string, long)` bleibt lauffähig, in C# `[Obsolete]` und im Editor ausgeblendet, in Bolt als Überladung (Bolt-Fixtures speichern Werte über dem int-Bereich). `Mathf.ToRadians`/`ToDegrees` in C# und Bolt. `Rigidbody2D.AngularVelocity` bleibt rad/s wie Joint-Motoren und `Rigidbody3D`; eine Umstellung auf Grad/s hätte bestehende Spiele still verändert. Die Einheit steht jetzt in der XML-Doku (damit in `funke api show`), in `Physics-2D.md`, `funke-script-physics` und der Einheitentabelle in `funke-script-entities`. Nachweis: xUnit `MathfAngleConversionTests`, `PlayerPrefsIntegerTests` (gemeinsamer Slot, 64-Bit-Wert, Klemmen, alte Überladung, Neuladen).

**Ausgangslage:**

- `PlayerPrefs.SetInt(string, long)`, aber `GetInt` gibt `int` zurück (geklemmt); `GetLong` existiert, ist aber nicht naheliegend.
- `Mathf` hat `Deg2Rad`/`Rad2Deg`, aber keine Methoden wie `ToRadians`/`ToDegrees`; der einzige Compilefehler im Testspiel kam von `Mathf.ToRadians`.
- `Rigidbody2D.AngularVelocity` reicht den Wert unverändert an `b2Body_SetAngularVelocity` weiter (rad/s), während `Transform2D.Rotation` in Grad arbeitet. Weder XML-Doku noch `funke api show Rigidbody2D` nennen die Einheit.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-ScriptCore/Source/Funke/Core/PlayerPrefs.cs`
- `Funke:Funke-ScriptCore/Source/Funke/Math/Mathf.cs`
- `Funke:Funke-ScriptCore/Source/Funke/Scene/ComponentsPhysics2D.cs` (`AngularVelocity`)
- `Funke:Funke-Engine/src/Components/Physics/Rigidbody2DComponent.cpp`
- Bolt-Bindings (`Funke-Engine/src/Scripting/Bolt/ComponentSlots.inc`)

**Anweisungen:**

1. `PlayerPrefs`: `SetInt(string, int)` ergänzen oder die Paarung anders symmetrisch machen, ohne bestehende Aufrufer mit `long` zu brechen (`SetLong` + Obsolete-Hinweis ist eine Option). Gespeicherte Werte bleiben lesbar.
2. `Mathf.ToRadians(float)` und `Mathf.ToDegrees(float)` ergänzen.
3. Einheit von `AngularVelocity` entscheiden: entweder Grad/s wie beim Transform (Umrechnung an der API-Grenze, C# und Bolt gleich, Migrationshinweis) oder rad/s beibehalten und in XML-Doku, Namen oder API-Ausgabe eindeutig machen. Gleiches für 3D und für Joint-Geschwindigkeiten prüfen.

**Abnahme:**

- [x] xUnit-Tests für die neuen Überladungen/Methoden; bestehende PlayerPrefs-Tests bestehen.
- [x] `funke api show Rigidbody2D` nennt die Einheit von `AngularVelocity`; Skills und Doku stimmen damit überein.

<a id="task-edt-055"></a>

### EDT-055 – Zahlen in Script-Logs unabhängig von der Systemsprache formatieren

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** durch Test belegt

**Stand 17.12.2026:** Entschieden für einen `LogInterpolatedStringHandler`: `Log.Trace/Info/Warn/Error` und `Print` (EntityScript, SceneSystem, GlobalSystem) haben eine Überladung, die `$"..."` direkt mit `CultureInfo.InvariantCulture` formatiert. Die Thread-Kultur bleibt unverändert, damit Spieltexte, `ToString()`, `string.Format` und `Localization` weiter die Kultur des Spielers nutzen. Gleicher Code für .NET und Mono. Bolt nicht geändert. Doku: `Scripting.md` → Logging, Skill `funke-script-debugging`. Nachweis: xUnit `LogInvariantCultureTests` unter `de-DE` (`t=0.2`, Format- und Ausrichtungsangaben, `Print`; `ToString()`, ein vorab gebauter String und Verkettung bleiben `0,2`); `LogSourceTests` (Aufrufstelle) bestehen weiter.

**Ausgangslage:** Interpolierte Strings in `Log.*`-Aufrufen werden vor dem Aufruf mit der aktuellen Thread-Kultur formatiert. Testläufe und Werkzeuge, die Logs auswerten (`Run.ps1`, `[state]`-Zeilen, `funke test`), sehen dadurch je nach Rechner Komma oder Punkt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-ScriptCore/Source/Funke/**/Log*.cs`
- .NET- und Mono-Hoststart (Kultur der Script-Threads)
- `Funke:Funke-ScriptCore/Source/Funke/Core/Localization.cs` (eigene Kultur für Spieltext, nicht verändern)

**Anweisungen:**

1. Entscheide zwischen einem `InterpolatedStringHandler` für `Log.*`, der invariant formatiert, und einer invarianten Standardkultur für Script-Threads. Spieltexte, die bewusst die Kultur des Spielers nutzen, dürfen nicht unbeabsichtigt umgestellt werden.
2. Verhalten auf Desktop (.NET) und Mono-Plattformen gleich halten.
3. Entscheidung in der Logging-Doku und im Skill `funke-script-debugging` festhalten.

**Abnahme:**

- [x] Ein Test unter `de-DE` zeigt `0.2` im Log.
- [x] Ein Test zeigt, dass kulturabhängige Spieltexte (Localization) unverändert formatiert werden.

<a id="task-edt-056"></a>

### EDT-056 – Standardwerte der Physik-Layer nicht vollständig in `project.json` schreiben

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P3 · **Art:** Pflege/Refactoring · **Belegstatus:** durch Test belegt

**Stand 17.12.2026:** `FunkeProjectSerialization.cpp` schreibt `names` bis zum letzten vom Standard abweichenden Layer, mindestens aber die sechs eingebauten Namen, und `collisionMasks` nur bis zur letzten geänderten Zeile (ohne Änderung gar nicht). Der Leser war schon tolerant: fehlende Namen werden „Layer N“, fehlende Masken bleiben alle Bits; damit lesen auch ältere Engines das kompakte Format. Ein neues Projekt spart rund 120 Zeilen. `threading` und `graphics` schreiben weiterhin alle Werte; das ist nicht Teil dieser Aufgabe. Nachweis: Doctest `Physics layers: project.json only lists layers that differ from the defaults` (frisches Projekt, geänderter Layer 9 mit Maske, alte Datei mit 64 Zeilen) und angepasster Test `Default is reserved` (erwartet jetzt 6 statt 64 Namen).

**Ausgangslage:** Ein frisches Projekt hat eine `project.json` mit gut 200 Zeilen. Den Großteil machen `physicsLayers.names` (64 Namen) und `collisionMasks` (64 uint64-Werte) aus, die `FunkeProjectSerialization.cpp` immer vollständig schreibt. Die wenigen Einstellungen, die ein Spielautor ändert, sind dadurch schwer zu finden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Project/FunkeProjectSerialization.cpp` (Schreiben ~Z. 703, Lesen ~Z. 1265)
- `PhysicsLayerSettings` (Standardnamen und -masken)
- Projektvorlagen und `funke create`

**Anweisungen:**

1. Nur Layer schreiben, deren Name oder Maske vom Standard abweicht (zum Beispiel als Objekt `index → {name, mask}`), oder Namen bis zum letzten benannten Layer kürzen. Fehlende Einträge beim Lesen auf den Standard setzen.
2. Bestehende `project.json` im alten Format weiterhin lesen; Rundreise alt → neu → alt verlustfrei (Skill `funke-serialize-field`).
3. Prüfen, ob weitere Blöcke (zum Beispiel `threading`, `graphics`) ebenfalls nur Abweichungen schreiben sollten; das gesondert festhalten, nicht nebenbei umbauen.

**Abnahme:**

- [x] Ein frisch erzeugtes Projekt enthält keine Standard-Layerlisten mehr.
- [x] Ein Test lädt ein altes Projekt mit allen 64 Layern und eines mit geänderten Masken korrekt.

<a id="task-edt-057"></a>

### EDT-057 – Eigene benannte Seitenverhältnisse anlegen und vorhandene mit Beschreibung anzeigen

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** Nutzerwunsch (Screenshot der Game-View-Auswahl, 17.12.2026)

**Stand 22.12.2026:** Eigene Verhältnisse liegen in `project.json` (`customAspects` mit `id`, `name`, `width`, `height`), weil Game View und Build sie teilen; die Liste fehlt, wenn sie leer ist, und der Export kopiert sie mit. Anlegen über „Add Custom...“ im Menü der Game View (ein Textfeld, z. B. „Pixel 9a 1080x2400“), Umbenennen und Löschen unter *Project Settings › Display › Custom Aspect Ratios*. Editor, Vorschaubild, Build-Einstellung und Runtime lösen über `FunkeProject::ResolveAspect` auf. Geprüft im laufenden Editor: 1080 × 2400 rahmt 203 × 451 Pixel, Umbenennen behält beide Auswahlen, Löschen führt zu „Free Aspect“ mit Warnung. Im Player bei 1280 × 720 ist das Bild 324 Pixel breit (0,45). Tests: `Custom aspect ratios round-trip and keep selections by id`, `Custom aspect text needs a size in whole numbers`. Dabei behoben: Die Knöpfe zum Verschieben und Löschen von Physik-Layern waren immer deaktiviert. [Doku](Documentation/Editor/UI-Editor.md#custom-aspect-ratios)

**Ausgangslage:** Die Seitenverhältnis-Auswahl der Game View bietet nur feste Einträge: „Project (…)“, „Free Aspect“, „16:9“, „21:9“, „4:3“, „3:2“, „9:16“. Sie stammen aus `k_AspectRatioPresets` (`constexpr std::array`), dieselbe Liste speist *Project Settings › Build › Aspect Ratio*. Gespeichert wird das Label als Schlüssel (`gameViewAspect`, `buildAspect` in `project.json`); unbekannte Labels fallen still auf „Free Aspect“ zurück. Eigene Verhältnisse, etwa für ein bestimmtes Handy (19.5:9, 20:9) oder ein Hochformat-Tablet, lassen sich nicht anlegen. Die Einträge sagen außerdem nicht, wofür sie stehen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Collections/AspectRatio.hpp` (`k_AspectRatioPresets`, `AspectRatioFromLabel`, `AspectRatioPresetIndexFromLabel`)
- `Funke:Funke-Editor/src/Systems/ImGuiEditorLayerViewport.cpp` (Game-View-Combo ~Z. 2990, `GetGameViewAspect` ~Z. 1582, Laden ~Z. 2950, Kamera-Framing ~Z. 699)
- `Funke:Funke-Editor/src/Systems/ImGuiEditorLayerSettingsRendering.cpp` (Build-Aspect-Combo ~Z. 175)
- `Funke:Funke-Engine/src/Project/FunkeProjectSerialization.cpp` (`gameViewAspect`, `buildAspect` schreiben/lesen)
- `Funke:Funke-Runtime/src/RuntimeApplication.cpp` (`AspectLock` aus `BuildAspect`)
- `Funke:Github-Docs/Documentation/Editor/Editor.md`

**Anweisungen:**

1. **Beschreibungen für die eingebauten Einträge.** Anzeigename und gespeicherter Schlüssel trennen: Der Schlüssel bleibt `"16:9"` usw., damit vorhandene `project.json` unverändert laden. Eine Beschreibung nur dort ergänzen, wo es ein gängiges Wort gibt, zum Beispiel „16:9 (Landscape)“, „9:16 (Portrait)“, „21:9 (Ultrawide)“. Für „4:3“ und „3:2“ nur ein Wort setzen, wenn es eindeutig passt (etwa „4:3 (Classic)“); sonst ohne Zusatz lassen. Die Auswahl in Game View und Build-Einstellungen zeigt dieselben Namen.
2. **Eigene Seitenverhältnisse.** Am Ende der Auswahl einen Eintrag „Add Custom…“ mit kleinem Dialog: Name (frei, zum Beispiel „Landscape“ oder „Pixel 9a“), Breite und Höhe als ganze Zahlen (Verhältnis oder Pixelauflösung, z. B. 1080 × 2400). Angezeigt wird „Name (W:H)“. Eigene Einträge lassen sich umbenennen und löschen (Kontextmenü oder Bearbeiten-Knopf in der Liste).
3. **Speicherort festlegen und begründen.** Vorschlag: im Projekt (`project.json`, Liste `customAspects` mit `id`, `name`, `width`, `height`), damit Game View *und* Build-Seitenverhältnis sie verwenden können und das Team dieselben Einträge sieht. Gespeichert wird eine stabile `id`, nicht der Name, damit Umbenennen keine Auswahl bricht. Nur Abweichungen schreiben (leere Liste weglassen, vgl. EDT-056).
4. **Auflösung überall über eine Funktion.** `AspectRatioFromLabel` und die Index-Suche durch eine Auflösung ersetzen, die eingebaute und projekteigene Einträge kennt; Editor-Kamera-Framing, Game View, Build-Einstellungen und Runtime-`AspectLock` nutzen sie. Ein gelöschter oder unbekannter eigener Eintrag fällt wie bisher auf „Free Aspect“ zurück, aber mit einer Warnung im Log statt still.
5. Wenn das Build-Seitenverhältnis auf einen eigenen Eintrag zeigt, muss der exportierte Player ihn auflösen können (die Liste wird mit `project.json` ausgeliefert; prüfen, ob der Export sie mitnimmt).
6. Doku in `Editor.md` (Game View) ergänzen; Changelog-Fragment `changes/Added/custom-aspect-ratios.md`.

**Abnahme:**

- [x] Die eingebauten Einträge zeigen passende Beschreibungen; ein altes Projekt mit `"gameViewAspect": "16:9"` lädt ohne Änderung der Datei auf denselben Eintrag.
- [x] Ein eigener Eintrag „Landscape“ 1080 × 2400 lässt sich anlegen, auswählen, umbenennen und löschen; die Game View rahmt danach im richtigen Verhältnis (Screenshot über `funke editor screenshot`).
- [x] Ein eigener Eintrag als Build-Seitenverhältnis wirkt im Runtime-Lauf (`Run.ps1 -App Runtime`).
- [x] Doctest: Rundreise `customAspects` in `project.json`, Umbenennen behält die Auswahl, gelöschter Eintrag → „Free Aspect“ mit Warnung.

<a id="task-edt-058"></a>

### EDT-058 – Veraltetes natives Funke.UI-Paket nach einem Engine-Rebuild selbst neu bauen

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** durch Test und Editor-Lauf belegt

**Stand 18.12.2026:** Veraltet zählt jetzt jedes Paket, das der Projekt-Workspace aus Quellen baut (auch Engine-Pakete wie Funke.UI): native Schicht ohne ladbaren Build für die laufende Engine, Workspace-Build älter als seine Quellen, oder C#-Assembly fehlt bzw. ist älter als ihre Quellen (`PackageHostDetail::FindStaleProjectNativePackages`, `PackageAutoRebuild::Inspect` in Funke-Tooling). Der Editor baut beim Öffnen im Hintergrund neu, der Startbildschirm zeigt Paketnamen und Fortschritt, die Szene lädt erst danach (`PackageAutoRebuildTask`). Launcher und `funke run` bauen vor dem Start. Schlägt der Bau fehl, öffnet das Projekt ohne das Paket, ein Fenster zeigt Fehler, Log (`.funke/build/packages/auto-rebuild-<Konfiguration>.log`) und Befehl; derselbe Fehlschlag wird für gleiche Engine und Quellen nicht wiederholt (`auto-rebuild-<Konfiguration>.json`). `BuildProjectPackages` benennt gesperrte Paket-DLLs/PDBs in `*.locked-<Zeit>` um und löscht freie Reste. Belege: `Tests/Funke-Editor-Tests/src/PackageAutoRebuildTests.cpp`; UIShowcase-Kopie mit Paket gegen alte Engine → „Rebuilt package(s) Funke.UI, Funke.UI.CSharp in 12.5 s“, HUD im Play-Modus sichtbar; zweiter Start ohne Neubau; absichtlich kaputtes Projektpaket → Fehlerfenster, beim nächsten Start kein erneuter Versuch. Offen: ein Editor, der beim Engine-Rebuild schon läuft, lädt die neu gebauten DLLs erst nach einem Neustart (laufende Engine ≠ neue Engine).

**Ausgangslage:** Nach jedem Engine-Rebuild (auch aus einer parallelen Sitzung) überspringt der PackageHost `Pkg.Funke.UI.Native` mit „package was built against a different Funke-Engine binary“. Das HUD wirft dann beim Start „The Funke.UI native package is not loaded“. Das Log nennt den Grund, aber wer arbeitet, während die Engine neu gebaut wird, hat jedes Mal ein kaputtes HUD, bis er `funke package build --force` selbst aufruft. Im Bericht passierte das zweimal in einer Sitzung.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Packages/` (PackageHost: ABI-Prüfung und Überspringen)
- `Funke:Funke-Tooling/` (Paket-Workspace-Build, `funke package build`)
- `Funke:Funke-Editor/` (Play-Start, Skript-Kompilierung)

**Anweisungen:**

1. Wenn die ABI-Prüfung eines Projektpakets fehlschlägt und die Paketquelle vorliegt, im Editor (vor Play bzw. beim Laden) den Paket-Workspace automatisch neu bauen und das Paket danach laden, statt es zu überspringen. Eine Statusmeldung zeigt, dass gebaut wird.
2. Gesperrte alte DLLs wie bei `Build.ps1` beiseite benennen statt zu scheitern.
3. Nur wenn der Neubau fehlschlägt, bleibt die heutige Meldung, ergänzt um den Befehl zum manuellen Neubau.

**Abnahme:**

- [x] Engine neu bauen, Editor mit einem Funke.UI-Projekt öffnen, Play: das HUD erscheint ohne manuellen Schritt; das Log zeigt den automatischen Neubau.
- [ ] Gleiches mit einem Editor, der beim Engine-Rebuild schon läuft.

<a id="task-edt-060"></a>

### EDT-060 – Doppelte Widget-IDs in Funke.UI melden und Unteransichten eigene ID-Bereiche geben

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** durch Test belegt

**Stand 18.12.2026:** `Document::Submit` lehnt einen Baum mit doppeltem Schlüssel nicht mehr ab: das spätere Widget fällt weg, Kinder unter dem Schlüssel hängen am ersten, und `Document::Duplicates()` merkt sich jeden Schlüssel einmal (ohne Allokation im Normalfall; Benchmark weiter „0 allocations“). `Funke_UI_Submit` meldet neue Duplikate mit Rückgabe 2; `WidgetCanvas.Submit` schreibt dann je Schlüssel einmal eine Warnung ins Engine-Log mit Schlüssel, beiden Arten, Texten, Baum-Indizes und Eltern, in Debug-Builds des Pakets zusätzlich mit Steuerelement und Aufrufstelle aus `WidgetTree.Add`; `WidgetCanvas.DuplicateKeys` und `DuplicateKeyFound` geben die Meldungen weiter. Im Editor gespeicherte Canvases lehnen Duplikate weiter ab. ID-Bereiche je Unteransicht gab es schon als `Ids` (`new Ids("hud")["crosshair"]`, `Ids.Of("hud/crosshair")`). Nachweis: `DuplicateKeyTests` in `packages/Funke.UI/tests/DocumentTests.cpp` und `InspectorTests.DuplicateKeys` in `packages/Funke.UI.CSharp/tests` (eine Warnung bei drei Submits mit demselben Fehler, beide Widgets genannt, zwei `Ids`-Bereiche mit gleichem lokalen Namen ohne Kollision; Debug-Lauf mit Aufrufstelle). [Funke.UI](Documentation/Packages/Funke-UI.md#duplicate-keys)

**Ausgangslage:** Widget-IDs sind handvergebene Zahlen. Im Bericht kollidierte das Fadenkreuz (ID 8) mit einer Abschnittsüberschrift des Menüs (ID 8), sobald beide im selben Baum lagen. `Submit` lehnt doppelte IDs ab, sagt aber nicht welche und von wo.

**Dateien und Einstiegspunkte:**

- `Funke:packages/Funke.UI/src/Document.cpp` (`Submit`, ID-Index)
- `Funke:packages/Funke.UI.CSharp/Source/Package.cs` (`WidgetTree`, `WidgetCanvas.Submit`)

**Anweisungen:**

1. Bei doppelter ID eine Ausnahme bzw. Logmeldung mit der ID und den beiden Widget-Arten/Texten.
2. Einen ID-Bereich pro Unteransicht anbieten, etwa `tree.Scope(baseId)` oder einen Schlüssel aus Text (`Key("hud/crosshair")`, wie `DockSpace` ihn intern nutzt), damit getrennt gebaute Teile nicht kollidieren.
3. In `Funke-UI.md` und dem UI-Skill zeigen.

**Abnahme:**

- [x] Ein Test mit zwei Widgets gleicher ID meldet beide.
- [x] Zwei Unteransichten mit denselben lokalen IDs laufen in einem Baum ohne Kollision.

<a id="task-edt-061"></a>

### EDT-061 – Unklare Stellen der Funke.UI-API glätten (Fit-Größe, Segmented-Wert, Live-Werte ohne Rebuild)

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Pflege/Refactoring · **Belegstatus:** Nutzungsbericht eines Agenten nach einem Spiel mit Funke.UI-HUD und Pausenmenü (18.12.2026)

**Stand 22.12.2026:** `Size.Fit`/`Size.Fill` und `e.Index` in C# und C++; Radio meldet weiterhin über die eigene ID, das ist dokumentiert. `State<T>` braucht keinen eigenen Modus: ein einfaches Feld, das `Build` liest, plus `Canvas.SetValue`/`SetText` genügt. Der Bridge-Test lässt einen Balken 120 Frames wachsen, `Builds` bleibt 1. Doku und Skill `funke-script-ui` angepasst. [Funke.UI](Documentation/Packages/Funke-UI.md#values-that-change-every-frame)

**Ausgangslage:** Drei Stellen kosteten Zeit: `Height = -1` bedeutet „an Inhalt anpassen“, was die API nicht zeigt; ein `Segmented`-Change liefert den gewählten Index als `float`-`Value`; und weil jede Zustandsänderung neu baut, musste der Wurf-Ladebalken gerundet werden, damit er nicht jeden Frame neu baut.

**Anweisungen:**

1. Benannte Konstanten oder Hilfen, z. B. `Size.Fit` (-1) und `Size.Fill` (0), in C# und C++; Beispiele und Doku darauf umstellen.
2. Für `Segmented`, `Tabs`, `Dropdown` und `Radio` eine ganzzahlige Lesart des Ereignisses anbieten (`e.Index`) und dokumentieren.
3. Für schnell wechselnde Werte (Balken, Zähler) den vorhandenen Weg ohne Rebuild (`canvas.SetValue`/`SetText`, gepatcht in place) in der Doku und im UI-Skill hervorheben; prüfen, ob `State<T>` einen „ohne Rebuild“-Modus für solche Werte braucht.

**Abnahme:**

- [x] Beispiele in `Funke-UI.md` nutzen die Namen statt -1/0.
- [x] Ein Ladebalken, der jeden Frame wächst, baut den Baum nicht neu (Zähler `Builds` im Test bleibt gleich).

<a id="task-edt-062"></a>

### EDT-062 – Nicht lesbare Feldwerte in Data Assets mit `funke validate` melden

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** im Lauf beobachtet und am Code geprüft; Nutzungsbericht eines Agenten nach dem 3D-Rennspiel „Neon Drift“ (22.12.2026)

**Stand 22.12.2026:** `funke validate` prüft die Werte von Data Assets, C#-`ScriptFields` und Prefab-Overrides gegen die Feldtypen der gebauten Spiel-DLL, mit den Parsern der Laufzeit (`ScriptInstanceManager.FieldCheck.cs`, `Funke-CLI/src/Commands/ScriptFieldChecks.cpp`). Szenen und Prefabs hatten dieselbe Lücke und sind mit abgedeckt. Unbekannte Klassen und Felder in Data Assets sowie verwaiste Asset-GUIDs sind Warnungen. Ohne aktuellen Script-Build erscheint ein Hinweis (`uncheckedFieldValues` bei `--json`). Die Laufzeitwarnung nennt Klasse, Feld und Datei. Nachweis: `FieldCheckTests` (C#-Suite 896/896), `scripts/ci/test_cli_field_values.py`, Kopien von sechs bestehenden Projekten ohne Fehlmeldung, ein Runtime-Lauf. Nicht geprüft: Linux und macOS; Bolt- und native Scriptfelder bleiben ungeprüft. [Command Line](Documentation/Editor/Command-Line.md#check-the-project)

**Ausgangslage:** Ein Generator schrieb `"Step": "np.float64(1.999558)"` in ein `float`-Feld. `funke validate` meldete 0 Fehler, denn für `.dataasset` prüft der Befehl nur, ob `type` vorhanden ist und ob jeder Feldwert ein String ist. Erst zur Laufzeit erschien die Warnung `Failed to parse script field value …`. Der Wert wurde nicht übernommen, das Spiel lief scheinbar normal weiter.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-CLI/src/Commands/AssetCommands.cpp` (Zweig `.dataasset`)
- `Funke:Funke-ScriptCore/Source/Funke/Interop/ScriptInstanceManager.Fields.cs` (Parser und Laufzeitwarnung)
- `Funke:.claude/skills/funke-make-a-game/references/data-driven.md` (Kodierung der Werte; Quelle unter `Skills/`)

**Anweisungen:**

1. Klären, woher der CLI-Befehl die deklarierten Feldtypen bekommt (z. B. über die gebaute Spiel-DLL). Fehlt sie, einen klaren Hinweis statt eines stillen Erfolgs ausgeben.
2. Werte gegen den Typ prüfen: Zahlen, `bool`, Vektoren, Farben, Enums, `Graph`, Referenzen und Listen einschließlich der Listenelemente. Möglichst den vorhandenen Parser verwenden, damit Prüfung und Laufzeit nicht auseinanderlaufen.
3. Unbekannte Feldnamen und unbekannte `type`-Klassen als Warnung melden.
4. Prüfen, ob `ScriptFields` in Szenen und Prefabs dieselbe Lücke haben, und sie gegebenenfalls mit beheben.
5. Die Laufzeitwarnung um Asset, Klasse und Feldname ergänzen.

**Abnahme:**

- [x] `np.float64(1.5)`, `1,25` und `abc` in einem `float`-Feld führen zu einem Fehler mit Datei und Feldname, Exitcode 1.
- [x] Ein fehlerhaftes Element in `List<float>` und `List<Vector3>` wird ebenfalls gemeldet.
- [x] Gültige Data Assets bestehender Projekte bleiben ohne neue Fehler.
- [x] Die Laufzeitwarnung nennt Asset und Feld.

<a id="task-edt-063"></a>

### EDT-063 – Doppelte Reaktion auf Aktivierungstasten zwischen UI-Fokus und Spielscript vermeiden

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** am Code geprüft, Doppelauslösung nicht im Lauf reproduziert; Nutzungsbericht eines Agenten nach dem 3D-Rennspiel „Neon Drift“ (22.12.2026)

**Stand 22.12.2026:** Doppelauslösung im Player reproduziert: Script und fokussierter Button reagierten je einmal auf Enter, Leertaste und Gamepad A. Scripts laufen vor der UI, daher markiert das Script die Taste: `Input.ConsumeKey` und `Input.ConsumeGamepadButton` (C#, Bolt, C++; Interop 84), auch für Funke.UI. Mit Aufruf reagierte im selben Lauf nur das Script; in Bolt mit Enter ebenso. Test: `UI ignores presses a script consumed and scripts still read them`. Ohne Aufruf unverändert. Der native C++-Aufruf ist über den Engine-Test belegt, nicht über ein eigenes Spielscript. [Doku](Documentation/Engine-Core/UI-Focus-Order.md#one-key-for-the-game-and-the-ui)

**Ausgangslage:** Enter, Leertaste und Gamepad A aktivieren den fokussierten Button, auch wenn ein Script dieselbe Taste mit `Input.GetKeyDown` auswertet; Pfeiltasten verschieben zugleich den Fokus. In der Fahrzeugauswahl konnte dadurch Enter das Rennen starten und zusätzlich den zuletzt fokussierten Pfeil-Button auslösen. In C# wurde keine Möglichkeit gefunden, eine Taste als verarbeitet zu markieren. Umgehung heute: `focusable: false` und eine eigene Sperre.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Systems/UIFocusSystem.cpp` (`navigation.Activate`)
- `Funke:Funke-ScriptCore/Source/Funke/UI/UIComponents.cs` (`Interactable.Focusable`)
- `Funke:Skills/funke/scripting/` (Skills `funke-script-ui` und `funke-script-input`)

**Anweisungen:**

1. Das Verhalten zuerst mit einem kleinen Test festhalten: fokussierter Button plus Script auf derselben Taste.
2. Reihenfolge von Scripts und UI-Ereignissen im Frame feststellen und danach entscheiden: Script markiert die Taste als verarbeitet, oder die UI meldet dem Script, dass sie die Taste genutzt hat.
3. Eine kleine API dafür in C# anbieten und den Bedarf für Bolt und native Scripts prüfen. Ohne ihre Nutzung bleibt das heutige Verhalten unverändert.
4. Muster und Umgehung in der UI- und Input-Dokumentation beschreiben.

**Abnahme:**

- [x] Ein Test belegt, dass Enter, Leertaste und Gamepad A bei Nutzung der API genau eine Aktion auslösen.
- [x] Bestehende Menüs verhalten sich ohne Änderung wie zuvor.
- [x] Doku und Skill zeigen ein Beispiel.

<a id="task-edt-064"></a>

### EDT-064 – Generator-Vorlage `funke_kit.py` für 3D-Projekte vervollständigen

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Fehler und Pflege · **Belegstatus:** am Code geprüft; Nutzungsbericht eines Agenten nach dem 3D-Rennspiel „Neon Drift“ (22.12.2026)

**Stand 22.12.2026:** `enc()` und `write_json` wandeln numpy-Werte um und lehnen NaN und Unendlich ab; neu sind `material(...)`, `f_material` und `instance(...)` für Prefabs; `KINDS` ist ergänzt. Nachweis: `scripts/ci/test_cli_field_values.py`, ein Runtime-Lauf mit verschachteltem Prefab, Override und Material, Skill-Prüfung ohne Befund.

**Ausgangslage:** `enc()` schreibt Kommazahlen mit `repr(v)`. `np.float64` ist eine Unterklasse von `float` und wird dadurch zu `np.float64(1.999558)`; das war die Ursache des Falls in EDT-062. Außerdem fehlen Hilfen für `.material`-Dateien und Material-Felder, und nur `Scene` besitzt `instance()`: verschachtelte Prefabs mussten über das interne `_uuid` von Hand geschrieben werden. `KINDS` kennt `.glb`, `.wgsl` und `.hdr` nicht; das ist nur kosmetisch, weil die Engine den Typ aus der Endung bestimmt.

**Dateien und Einstiegspunkte:**

- `Funke:Skills/funke/game/funke-make-a-game/templates/Tools/funke_kit.py`

**Anweisungen:**

1. Zahlen in `enc()` vor dem Schreiben in Python-Typen umwandeln (`float(v)`, `int(v)`); NaN und Unendlich mit klarer Meldung ablehnen.
2. `instance()` auch für `Prefab` anbieten, mit derselben Signatur wie bei `Scene`.
3. `f_material` und `material(...)` ergänzen, für Standardmaterial und eigene Shader; vorhandene Dateien wie bei `data_asset` standardmäßig nicht überschreiben.
4. Fehlende Endungen in `KINDS` ergänzen.
5. `scripts\dev\SyncSkills.ps1` und danach `scripts\dev\Test.ps1 -Suite Skills` ausführen.

**Abnahme:**

- [x] `enc(np.float64(1.5))` ergibt `1.5`, auch in Tupeln und Listen.
- [x] Ein mit dem Kit erzeugtes Prefab mit verschachtelter Instanz und eigenem Material besteht `funke validate` und lädt im Runtime-Lauf.
- [x] Bestehende Aufrufe und GUIDs bleiben unverändert.

<a id="task-gfx-052"></a>

### GFX-052 – Kleine Transformänderungen unabhängig von der Weltposition an Physik und Controller übergeben

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** durch Test belegt

**Stand 16.12.2026:** Neue Vergleiche `SamePose`/`SamePosition` (6 × Float-Epsilon relativ zum Betrag, also wenige Float-Schritte an der jeweiligen Koordinate) für Body-Sync, Body-Interpolation, Controller-Teleport und Controller-Interpolation. `Near` bleibt für Parameter (Masse, Radius, Skalierung) und die Kind-Collider-Relativpose. Neue Zähler `ExternalPoseChanges` und `PresentSkips` in `PhysicsSyncStats3D`. Nachweis: `Physics3D: small transform edits reach bodies at any distance from the origin` (0,01/0,5 bei 0/1 000/10 000, Static/Kinematic/Dynamic), `Physics3D: moving, rotating and scaled hierarchies far from the origin never read as outside edits` (180 Schritte mit drei Present-Aufrufen je Schritt, 0 Fehlerkennungen) und `Character controller 3D: small transform edits teleport at any distance and walking never reads as one` (144 FPS auf 50 Hz). Mit der alten Regel schlagen 27 Prüfungen dieser Tests fehl; mit der neuen besteht die Engine-Suite 1228/1228. Nicht geprüft: echte Spielszenen im Runtime-Lauf. [Physics 3D](Documentation/Engine-Core/Physics-3D.md)

**Ausgangslage:** `Near(float, float)` vergleicht mit `1e-4 * max(1, |a|, |b|)`. Die Regel entscheidet auch, ob ein von Script, Inspector oder Parent geänderter Transform in den Jolt-Body beziehungsweise den Character Controller übernommen wird. Bei X = 10 000 gilt eine Verschiebung um 0,5 als gleich und wird verworfen. Bewegung durch Jolts eigene Integration ist nicht betroffen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3DInternal.hpp` (`Near`)
- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3DBodies.cpp` (Body-Sync und Interpolation)
- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3DCharacters.cpp` (Teleport-Erkennung und Interpolation)

**Anweisungen:**

1. Erkenne Positionsänderungen mit einer absoluten Toleranz nahe der Float-Auflösung an der jeweiligen Position oder über eine Transformrevision.
2. Lass die relative Regel für Größen wie Masse, Radius und Skalierung unverändert, soweit sie dort passt.
3. Prüfe, dass die Erkennung „Script hat bewegt" gegenüber der Interpolation nicht durch Rundung auslöst.

**Abnahme:**

- [x] Dieselbe kleine Verschiebung (zum Beispiel 0,01 und 0,5) kommt bei 0, 1 000 und 10 000 Einheiten bei Body und Controller an.
- [x] Die bestehenden Interpolations- und Controller-Tests bestehen weiter.

<a id="task-gfx-067"></a>

### GFX-067 – Screen-Space-Reflexionen zur Laufzeit aus C# umschalten

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** im Code belegt; Renderingvergleich mit einem Path-Tracing-Video in der Testszene „Courtyard“ (22.12.2026)

**Abhängigkeiten:** Folgeauftrag zu [GFX-056](#task-gfx-056).

**Ausgangslage:** `screenSpaceReflections` lässt sich nur in `project.json` und den Project Settings einstellen. In `Funke-ScriptCore` fehlt die Eigenschaft, während AO und indirektes Licht über `RenderSettings` umschaltbar sind. Ein Grafikmenü kann Reflexionen daher nicht anbieten, und Messungen können sie nicht im selben Lauf ein- und ausschalten.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-ScriptCore/Source` (`RenderSettings`, `GraphicsSettings`)
- C++-`RenderSettings` und die vorhandene AO-/Indirect-Bindung
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`
- Testszene: lokales Projekt `Funke/Projects/Courtyard` (`Tests/Input/views.json` rendert alle Blickpunkte, `cost.json` misst GPU-Pässe)

**Anweisungen:**

1. Eigenschaft nach dem Muster von AO und indirektem Licht ergänzen, auch in `Get`/`Apply`.
2. Prüfen, ob Bolt und natives Scripting dieselbe Lücke haben.
3. Skills und Dokumentation nachziehen.

**Abnahme:**

- [x] Ein Script schaltet SSR im laufenden Spiel zwischen Off, Low und High um, ohne GPU-Validierungsfehler.
- [x] Ein Test deckt Setzen und Zurücklesen ab.

**Ergebnis 22.12.2026:** `RenderSettings.ScreenSpaceReflections` in C#, auch in `Get`/`Apply`. Umschalten Off/Low/High im laufenden Spiel ohne Validierungsfehler geprüft (Courtyard, `Tests/Input/soft.json`), Setzen und Zurücklesen in `GraphicsQualitySettingsTests.cs`. Bolt fehlen neben SSR auch AO, indirektes Licht, Kaskaden und weiche Schatten; natives Scripting hat keinen Zugriff auf `RenderSettings`. Diese Lücke ist dokumentiert, nicht geschlossen.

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

<a id="task-qal-033"></a>

### QAL-033 – GPU-Dokumentation an den vorhandenen Lavapipe-CI-Nachweis angleichen

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Pflege/Refactoring · **Belegstatus:** Aus der Prüfung der externen Bewertung vom 16.12.2026 (Arbeitsstand nach `700a8ac3`), per Codelektüre bestätigt, nicht reproduziert.

**Stand 22.12.2026:** Beide Dokumente nennen jetzt CI-Lauf 49819175446 (Commit `83f282d3`: Treiberprüfung, Readbacks und Negativprobe bestanden, Artefakt hochgeladen) und als ersten Nachweis Lauf 43692056280 (`67e570bf`). Geprüft anhand der Job-Logs; das Artefakt selbst wurde nicht heruntergeladen. Die Probe ohne Vulkan-Treiber bleibt als nicht ausgeführt vermerkt. [GPU-Tests](Documentation/Editor/GPU-Regression-Testing.md)

**Ausgangslage:** `GPU-Regression-Testing.md` sagt „Linux/Lavapipe CI has not been run". `Testing.md` führt dagegen einen Linux-Lauf mit Lavapipe, bestandenen Readback-Stufen und Negativprobe auf.

**Dateien und Einstiegspunkte:**

- `Funke:Github-Docs/Documentation/Editor/GPU-Regression-Testing.md`
- `Funke:Github-Docs/Documentation/Editor/Testing.md`

**Anweisungen:**

1. Prüfe den verlinkten CI-Lauf und dessen Artefakt `Funke-GPU-Software-Vulkan`.
2. Ersetze die überholte Aussage durch den belegten Stand mit Commit und Lauf; lass nicht ausgeführte Proben (fehlender Vulkan-Treiber) als offen stehen.

**Abnahme:**

- [x] Beide Dokumente nennen denselben Stand und denselben Lauf.

<a id="task-qal-034"></a>

### QAL-034 – Kurzweg für sehr kleine Spiele in den Spiele-Skills anbieten

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** durch Skill-Prüfung belegt

**Stand 17.12.2026:** `funke-make-a-game` beginnt mit *Tiny game? Take the short path*: Pflichtlektüre etwa 500 Zeilen (SKILL.md bis *Workflow*, `scene-json.md`, benötigte Abschnitte aus `scene-json-components.md`, `data-driven.md` und `testing.md`), zehnzeiliger Brief ohne Design-Language-Dokument und Stilprobe, `funke api show/search` vor dem Schreiben. `scene-json.md` (42 KB) ist geteilt in `scene-json.md` (17 KB: Datei, Entities, Scripts, Prefabs, Minimalszene, Checkliste) und `scene-json-components.md` (26 KB: alle Komponentenschlüssel); Verweise in neun Skills auf Komponentenabschnitte zeigen auf die neue Datei. Hausregeln unverändert.

**Ausgangslage:** `funke-make-a-game` mit seinen Referenzen umfasst rund 1 600 Zeilen; `scene-json.md` ließ sich nicht in einem Leseaufruf lesen. Für ein Ein-Bildschirm-Spiel ist die vollständige Vorproduktion (Brief, Palette, Stilprobe) zu schwer; der Agent hat sie gekürzt.

**Dateien und Einstiegspunkte:**

- `Funke:Skills/funke/game/funke-make-a-game/SKILL.md` und `references/*.md`
- `Funke:Skills/funke/game/funke-make-a-game/references/scene-json.md`
- `Funke:Skills/funke/game/funke-make-a-game/references/pre-production.md`

**Anweisungen:**

1. Im Skill einen Abschnitt „Kleines Spiel" ergänzen: wann er gilt, welche drei bis vier Referenzen nötig sind, welcher Brief reicht und welche Schritte entfallen dürfen.
2. `scene-json.md` so aufteilen oder mit einem Inhaltsverzeichnis mit Sprungmarken versehen, dass jeder Teil in einem Leseaufruf passt.
3. Keine Regeln streichen, die Fehler verhindern; nur Lesereihenfolge und Umfang steuern.

**Abnahme:**

- [x] Der Kurzweg nennt höchstens etwa 500 Zeilen Pflichtlektüre.
- [x] `Test.ps1 -Suite Skills` besteht; `SyncSkills.ps1 -Check` meldet nichts.

<a id="task-qal-035"></a>

### QAL-035 – Lange Runtime-Bauphase beim Export erklären und den Fortschritt nicht zurückspringen lassen

**Komplexität:** K2 · **Status:** erledigt · **Priorität:** P2 · **Art:** Fehler und Prüfauftrag · **Belegstatus:** zwei Exporte beobachtet, Ursache der zweiten Bauphase offen; Nutzungsbericht eines Agenten nach dem 3D-Rennspiel „Neon Drift“ (22.12.2026)

**Stand 22.12.2026:** Ursache der zweiten Bauphase: Der Dist-Build trug eine Build-ID über das ganze Repository, sodass jede Änderung die Engine neu linkte (rund 70 s). Sie umfasst jetzt nur Engine-Quellen. Gemessen mit einer Kopie von ChunkWalk (Windows): vorher 252,4 s und 114,6 s; nachher 118,6 s (einmalige Umstellung), dann 11,0 s und 10,9 s nach einer neuen Datei im Repository. Ein direkter MSBuild-Wiederholungslauf kompilierte 0 Dateien. Fortschritt sinkt nicht mehr (`ProgressTracker`), die Anzeige nennt Variante und Dauer, `--verbose` die Zeit je Schritt, und die Asset-Prüfung nennt die geänderten Dateien. Tests: `Build progress never falls and lists every step`, `Build input changes name the files`.

**Ausgangslage:** Der erste Release-Export eines 52-MB-Spiels aus dem Engine-Checkout dauerte 3:23 min (ohne Zeiten je Schritt), der zweite brach nach 65 s ab, weil die Projekt-Assets während des Exports geändert wurden; diese Ablehnung ist richtig. Im zweiten Lauf entfielen 48 s auf `Building runtime (Dist)`, also auf den Bau der Engine-Variante `v2-3d-notextshaping`. Ob er nötig war (parallele Quelländerungen) oder vermeidbar ist, wurde nicht geprüft. Die Anzeige nennt weder Variante noch Grund. Zudem springt sie von 78 % auf 75 %, weil `Trimming .NET runtime` fest 0,75 meldet und nach `Optimizing scene assets` (0,78) läuft.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Build/GameBuilder.cpp` (`Building runtime`, `OptimizeSerializedAssets`, `TrimBundledDotNetRuntime`)

**Anweisungen:**

1. Fortschrittswerte in Ausführungsreihenfolge bringen und einen Rückschritt zentral in `Report` verhindern.
2. Beim Bau einer Runtime-Variante anzeigen, dass die Engine kompiliert wird und dies vor allem beim ersten Export dauert.
3. Zwei Exporte nacheinander ohne jede Quelländerung messen, Zeit je Schritt. Wird erneut kompiliert, die Ursache finden und beheben.
4. Zeit je Schritt mit `--verbose` ausgeben.
5. Bei geänderten Assets die betroffenen Dateien in der Fehlermeldung nennen.

**Abnahme:**

- [x] Der gemeldete Fortschritt sinkt in keinem Export (Test).
- [x] Messwerte für ersten und zweiten Export ohne Änderung liegen vor; der zweite kompiliert keine Engine-Dateien.
- [x] Die Integritätsprüfung der Assets bleibt erhalten und nennt mindestens eine geänderte Datei.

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

<a id="task-edt-012"></a>

### EDT-012 – Transaktionsgrenzen beim Managed-Assembly-Wechsel überprüfen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** prüfen

**Verbleibende Arbeit und Abnahme:**

- [x] Native Drain-/Teardown-/Recreate-Sequenz beim Managed-Assembly-Wechsel mit Fehlern und erfolgreichem Retry im vollständigen Host prüfen. Managed Registrierung sowie fehlschlagendes OnStart/OnDestroy über echte unmanaged Einstiegspunkte sind getestet; dies ersetzt den nativen Gesamtablauf nicht.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-ScriptCore/Source/Funke/Interop/ScriptInstanceManager.cs`
- `Funke:Funke-Engine/src/Scripting/ScriptEngine.cpp`
- `Funke:Funke-Engine/src/Scripting/ScriptSystem.cpp`
- `Funke:Tests/Funke-ScriptCore-Tests/ScriptAssemblyReloadTests.cs`
- `Funke:Tests/Funke-Engine-Tests/src/ManagedAssemblySwapTests.cpp`

**Stand 11.12.2026:** `ManagedAssemblySwapTests.cpp` prüft den Wechsel im vollständigen Host (hostfxr/CoreCLR, ScriptEngine, ScriptSystem, geladene Szene) mit der Fixture `Tests/Fixtures/ManagedAssemblySwap`: blockierter Drain lässt Szene und Assembly unverändert, fehlschlagendes OnDestroy beendet trotzdem genau einmal, fehlschlagendes OnStart nach Commit, erfolgreicher Retry, jeweils im Edit- und Play-Modus. Opt-in, weil .NET startet und `dotnet build` läuft: `FUNKE_TEST_MANAGED_RELOAD=1`, dann `Test.ps1 -Suite Engine -Filter "*assembly swap*"` (lokal bestanden). Nicht in CI verdrahtet.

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

<a id="task-edt-043"></a>

### EDT-043 – Glyphen-Vorwärmung und Erstbenutzung auf der GPU messen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Der Prewarm-Fehler ist behoben: `FontPrewarm` füllte einen Glyph-Cache, den geshapter Text nicht liest. Erstbenutzungsspitzen vorher/nachher, Cache-, Fallback- und Sprachwechselfälle sind gemessen (D3D12, RX 7800 XT). [Glyph-Vorwärmung](Documentation/Engine-Core/Glyph-Prewarming.md)

**Abhängigkeiten:** PRF-001 (erledigt; siehe Vertragsdokumentation)

**Verbleibende Arbeit und Abnahme:**

- [x] Vollständigen Engine-Link, GPU-Ersttext-Spike vorher/nachher sowie reale Cache-, Fallback- und Sprachwechsel prüfen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Text/Font.cpp`
- `Funke:Funke-Engine/src/Graphics/Text/TextRenderer.cpp`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`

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

<a id="task-edt-048"></a>

### EDT-048 – World-Writes über Transform-Referenzen unter Parents korrigieren (C# und Bolt)

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** durch Test belegt

**Stand 16.12.2026:** Vertrag: World-Writes berücksichtigen den Parent. Die Sicht hat keinen Registry-Zugriff (auch in Jobs sicher) und leitet die Parent-Pose aus dem World/Local-Paar der Zeile ab (Komposition wie `TransformHierarchySystem::ProcessSubtree`). Ist World gleich Local (Wurzel oder Identitäts-Parent), bleiben die Writes reine Zuweisungen wie bisher; das kostet drei Vergleiche. `Local*`-Writes aktualisieren jetzt sofort die World-Werte (vorher bis zum nächsten Durchlauf falsch, danach gleich). Grenzen, dokumentiert: Writes direkt nach einer reinen Local-Änderung über eine andere API oder bei einem in diesem Frame bewegten Parent nutzen die Parent-Pose des letzten Durchlaufs (wie `Transform2D`); bei lokaler Skalierung 0 auf einer Achse zählt die Parent-Skalierung dort als 1. `NativeTransform3D` war bereits sauber (Position/Rotation/Scale lokal, World nur lesbar), unverändert. Nachweis: Bolt end-to-end mit echtem Compiler und Hierarchiedurchlauf (`Bolt world writes through TransformRef keep a child under its rotated, scaled parent`, Fixture `TransformRefParentProbe.bolt`; mit der alten Fassung x = 28,96 statt 12). C#: `NativeTransform2DParentTests` (5 Fälle) gegen die nachgebildete Komposition, kein engine-gehosteter C#-Lauf; mit der alten Fassung scheitern 4 von 5. Suites: Engine 1244/1244 mit `FUNKE_TEST_BOLT_SDK`, Editor 379/379, C# 846/846. Nicht gemessen: Kosten in großen `QueryRef`-Schleifen. [Native component structs](Documentation/Scripting/Scripting.md#native-component-structs)

**Ausgangslage:** `NativeTransform2D.Position`, `Rotation` und `Scale` schreiben denselben Wert in das World- und das Local-Feld. Für Wurzeln stimmt das. Bei einem Kind unter einem Parent auf X = 10 ergibt `Position.X = 12` Local = 12 und nach dem Hierarchiedurchlauf World = 22. Die normalen Script-Bindings rechnen den Parent ein. Die Bolt-Fassung hat dieselben Setter.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-ScriptCore/Source/Funke/Native/NativeTransform2D.cs`
- `Funke:Funke-ScriptCore/Source/Funke/Native/NativeTransform3D.cs` (auf dasselbe Muster prüfen)
- `Funke:Funke-BoltScriptCore/Source/Funke/Native/NativeTransform2D.bolt`
- `Funke:Tests/Funke-ScriptCore-Tests/NativeComponentMirrorTests.cs`

**Anweisungen:**

1. Lege einen Vertrag fest: entweder berücksichtigen World-Writes den Parent, oder der direkte Zugriff schreibt nur lokal und bietet World nur lesend an.
2. Setze ihn in C# und Bolt gleich um; ein nicht unterstützter Write muss erkennbar scheitern statt falsch zu rechnen.
3. Dokumentiere den Vertrag bei QueryRef und den nativen Spiegeln.

**Abnahme:**

- [x] Ein Test mit Parent zeigt für Property-Zugriff und Referenz dieselbe Weltposition nach dem Hierarchiedurchlauf, in C# und Bolt.
- [x] Wurzel-Entities und Local-Writes verhalten sich unverändert.

<a id="task-edt-049"></a>

### EDT-049 – Dauerhaften Fehlerzustand für native Script-Attachments einführen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** durch Test belegt

**Stand 16.12.2026:** `ScriptInstance` trägt einen Fehlerzustand (Meldung + Ladegeneration des nativen Hosts). Wirft ein Callback, wird die Instanz wie bisher abgebaut (`OnDisable`/`OnDestroy`), der Zustand gesetzt und `TryCreateInstance` sowie `AddScriptByName` erzeugen sie nicht neu. Aufgehoben wird er durch jede neue native Ladegeneration (Rebuild), eine frisch geladene Szene (neue Attachments, Play-Start) oder `ScriptSystem::RetryNativeScript` (Inspector-Schaltfläche **Retry**). Die Fehlermeldung wird einmal geloggt; `funke editor status` listet betroffene Attachments unter `scripts.stoppedNative`. Testnaht: `NativeScriptHost::LoadLinkedScripts(create, destroy, has, name)`, weil die `REGISTER_SCRIPT`-Registry pro Modul existiert. Nachweis: `NativeScriptFaultTests.cpp` (Update wirft: `Start` 1×, Retry 1× mehr, neue Generation läuft wieder; Start wirft: 1×); ohne die Sperre `Start` 6× in 6 Frames. Suites: Engine 1246/1246, Editor 379/379, C# 846/846; Editor-Start ohne Warnungen. C# bleibt bewusst anders (loggt, läuft weiter, `OnStart` einmal), dokumentiert. Nicht geprüft: Inspector-Banner und Retry interaktiv im Editor, Play-Neustart im echten Editor. [Native C++ scripts](Documentation/Scripting/Scripting.md#native-c-scripts)

**Ausgangslage:** Wirft ein natives Script in `Start`, `Update` oder `FixedUpdate`, wird die Instanz zerstört und entbunden. Ein Fehlerzustand wird nicht gespeichert; das nächste Update erzeugt für das Attachment ohne Instanz eine neue Instanz und ruft `Start` erneut auf. Nebenwirkungen aus `Start` können sich so jeden Frame wiederholen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Scripting/EntityScriptOps.cpp`
- `Funke:Funke-Engine/src/Scripting/ScriptSystem.cpp` (Neuerzeugung bei `!HasAnyInstance()`)
- `Funke:Funke-Engine/src/Scripting/ScriptBuiltInHostsRuntime.cpp`
- `Funke:Funke-Engine/src/Scripting/ScriptInstance.hpp`

**Anweisungen:**

1. Speichere pro Attachment einen Fehlerzustand mit Meldung; ein fehlerhaftes Attachment wird nicht automatisch neu erzeugt.
2. Hebe den Zustand nach einem Rebuild der nativen DLL, nach Play-Neustart oder durch eine bewusste Retry-Aktion auf.
3. Zeige den Zustand im Inspector und über `funke editor` an.
4. Gleiche das Verhalten mit C# und Bolt ab und dokumentiere Abweichungen.

**Abnahme:**

- [x] Ein Script, dessen `Update` immer wirft, führt `Start` genau einmal aus und meldet den Fehler genau einmal.
- [x] Nach einem Rebuild läuft das Attachment wieder an.

<a id="task-edt-050"></a>

### EDT-050 – Optionalen Zustandstransfer für natives Hot Reload anbieten

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** Aus der Prüfung der externen Bewertung vom 16.12.2026 (Arbeitsstand nach `700a8ac3`), per Codelektüre bestätigt, nicht reproduziert.

**Ausgangslage:** Beim nativen Rebuild baut `NativeScriptHost::UnloadDLL` alle Instanzen ab; Laufzeitzustand außerhalb der Inspector-Felder geht verloren. C# und Bolt haben dafür `CaptureReloadState`. Während des Rebuilds werden nur die nativen Callbacks übersprungen, die übrige Simulation läuft weiter.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Scripting/NativeScriptHost.cpp`
- `Funke:Funke-Engine/src/Scripting/NativeScript.hpp`
- `Funke:Funke-Engine/src/Scripting/ScriptBuiltInHosts.cpp`

**Anweisungen:**

1. Ergänze ein optionales Paar aus Aufnahme und Wiederherstellung auf `NativeScript`, versioniert und ohne Zeiger in die alte DLL.
2. Lege fest, ob die Simulation während eines nativen Rebuilds pausiert, und dokumentiere es.
3. Verwirf den Zustand bei geändertem Layout kontrolliert und mit Meldung.

**Abnahme:**

- [ ] Ein Zähler in einem nativen Script übersteht einen Rebuild im Play-Modus.
- [ ] Ein Script ohne die neuen Methoden verhält sich wie bisher.

<a id="task-edt-052"></a>

### EDT-052 – Asset-Historie mit Größenbudget und ohne Blockieren des Editors ausführen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** Aus der Prüfung der externen Bewertung vom 16.12.2026 (Arbeitsstand nach `700a8ac3`), per Codelektüre bestätigt, nicht reproduziert.

**Ausgangslage:** `AssetFileHistory` erstellt Fingerprints, kopiert Inhalte und prüft Sicherung und Original erneut, alles synchron. Begrenzt ist nur die Anzahl (256 Schritte), nicht der Speicherplatz. Beim Import läuft die Registrierung mit 4 ms Budget pro Frame, das anschließende `RecordCreated` für alle importierten Wurzeln aber in einem Stück. Eine Blockierdauer wurde nicht gemessen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Undo/AssetFileHistory.cpp`
- `Funke:Funke-Editor/src/Gui/AssetBrowserImport.cpp`
- `Funke:Tests/Funke-Editor-Tests/src/UndoTests.cpp`

**Anweisungen:**

1. Miss zuerst den Abschluss eines großen Imports (zum Beispiel 1 GB in vielen Dateien) und halte die Blockierdauer fest.
2. Führe bei bestätigtem Befund Hashen und Kopieren als Job mit Fortschritt und Abbruch aus; die Sicherung bleibt vollständig oder der Schritt wird nicht aufgenommen.
3. Ergänze ein Datenmengenbudget für die Historie mit sichtbarer Meldung, wenn alte Schritte dafür entfallen.

**Abnahme:**

- [ ] Messwert vor und nach der Änderung liegt vor.
- [ ] Der Editor bleibt während der Sicherung bedienbar, und Undo des Imports stellt den Zustand weiter exakt her.

<a id="task-edt-059"></a>

### EDT-059 – Mehrere Funke.UI-Bildschirmebenen pro Szene erlauben und den Mount-Fehler erklären

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P1 · **Art:** Ausbau · **Belegstatus:** durch Tests und Lauf belegt; Anlass: Nutzungsbericht eines Agenten nach einem Spiel mit Funke.UI-HUD und Pausenmenü (18.12.2026)

**Stand 18.12.2026:** Jedes `WidgetCanvas.Mount()` und jede authored Bildschirm-Canvas ist eine eigene Ebene. Neu: `SortOrder` (höher = oben, bekommt Eingabe zuerst; Gleichstand: neueste oben), `Visible`, `Interactable` (false = sichtbar, Eingabe geht durch) und `Modal` (nimmt alle Eingaben, Ebenen darunter behalten ihren Fokus und fehlen dem Screenreader); C++ `SetLayer`/`GetLayer`. Zeiger und Touch fallen durch transparente Stellen auf die Ebene darunter; Tastaturfokus, Tab, Tippen, IME und Handy-Tastatur gehören immer genau einer Ebene, ein Klick oder Fokus auf einer anderen Ebene holt ihn dorthin. Screenreader sehen alle Ebenen in Malreihenfolge; Glas einer oberen Ebene verwischt die unteren. Weltcanvases bleiben eine pro Root; ein Fehlschlag nennt jetzt die Ursache (keine Script-Szene, Root schon belegt, keine Widget-Canvas-Komponente). Engine: `ScreenOverlay` erlaubt mehrere Bildschirm-Overlays mit `Order`/`SetOrder`, `GuiRenderer` malt sie von hinten nach vorn mit fortlaufenden Draw-Indizes. Nachweis: Doctest `ScreenOverlayTests` (Reihenfolge, Umsortieren, ein Overlay je Weltroot), C# `LayerTests` (Durchfallen, BlockPointer, Fehlermeldung), Lauf einer UIShowcase-Kopie mit Popup- und Debug-Ebene über Editor Bridge (Taps durch die transparente Ebene, Fokuswechsel, Tab bleibt in der Ebene, Modal sperrt, Ausblenden) und im Player (Screenreader: beide Ebenen; mit Modal nur die obere). Doku: `Funke-UI.md` → *Screen layers*, Skill `funke-component-ui-layout`.

**Ausgangslage:** Pro Szene gibt es genau eine Bildschirm-Canvas. Ein zweites `WidgetCanvas.Mount()` wirft eine Ausnahme, die die Ursache nicht nennt. Der Agent fand die Regel erst in der Doku und musste das Pausenmenü in die Ansicht des HUDs einbauen. HUD, Pausenmenü und Dialoge aus getrennten Skripten sind aber der Normalfall.

**Dateien und Einstiegspunkte:**

- `Funke:packages/Funke.UI/src/PackageEntry.cpp` (`Mount`, Host pro Szene, Paint-Reihenfolge)
- `Funke:packages/Funke.UI.CSharp/Source/Package.cs` (`WidgetCanvas.Mount`), `WidgetView.cs`

**Anweisungen:**

1. Sofort: die Ausnahme nennt die Regel und wer schon gemountet hat, z. B. „a screen canvas is already mounted by Hud on Camera“.
2. Ebenen ermöglichen: mehrere Bildschirm-Canvases pro Szene mit einer Reihenfolge (`Layer`/`Order`), jede mit eigenem Baum; Eingabe geht von oben nach unten, eine modale Ebene sperrt die darunter. Fokus, Screenreader und Tastatur über alle Ebenen konsistent.
3. Doku und UI-Skill: HUD + Pausenmenü als zwei Ansichten.

**Abnahme:**

- [x] Zwei `WidgetView`s (HUD und Pausenmenü) in einer Szene; das Menü liegt oben, nimmt die Eingabe und gibt sie beim Schließen zurück.
- [x] Die Fehlermeldung bei einem Konflikt nennt die Ursache (falls Ebenen deaktiviert sind).

<a id="task-gfx-009"></a>

### GFX-009 – Fullscreen-Lichtschleifen auf Zielgeräten vermessen und den größten Engpass reduzieren

**Komplexität:** K3 · **Status:** erledigt (Desktop und Android; iOS/Web ungeprüft; Folgepunkt für den dichten Fall siehe unten) · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Voraussetzungen:** Zusätzlich Gerätebereitstellung, native/mobile Builds und Benchmark-Läufe; ohne Gerätezugriff bleibt die betreffende Plattform offen.

**Ausgangslage:** Der Fragmentshader läuft über sichtbare Lichter und für Schatten über Occluder. Frühe Distanz-/Opazitätsabbrüche existieren; die README nennt Zielgeräteperformance ausdrücklich ungemessen.

**Stand 11.12.2026:** `Examples/create_showcase.py --bench` (Auflösung, Licht-/Occluderpool, Überlappung `sparse`/`dense`), `Examples/LightingBench.cs` (Matrix 0/1/8/32 Lichter × 0/8/64 Occluder, bricht ab, wenn das Paket andere Zahlen verwendet) und `Tests/benchmark_lighting.py` (Build, Desktop-A/B mit GPU-Zeit des Lichtpasses und Bildvergleich, Android-A/B mit Thermikstatus). Verbesserung: Occluder-Vorauswahl je Licht (64-Bit-Maske auf der CPU, `LightingView.hpp`; der Shader prüft nur erreichbare Occluder). Eine erste Variante mit `firstTrailingBit`-Schleife war unter D3D12 18× langsamer und wurde verworfen.
Desktop (RX 7800 XT, D3D12, 1280×720, 120 Warmup-/300 Messframes, 3 Wiederholungen, 144 Läufe ohne Fehler): Lichtpass bei 32 × 64 `sparse` 0,663 → 0,325 ms, bei `dense` 4,696 → 4,727 ms (+1 %); alle 72 Bildpaare pixelgleich, Paket-Smoketest bestanden.
Android (Pixel 9a, Mali-G715, Vulkan, 2424×1080, 60 Warmup-/240 Messframes je Konfiguration): **Der geplante Lauf mit 6 Durchgängen wurde nicht abgeschlossen, weil die USB-Verbindung zweimal abbrach.** Ausgewertet sind 4 vollständige Durchgänge (2 je Variante, Reihenfolge abwechselnd). Gemessen ist die Framezeit im Spielskript, keine GPU-Zeit (Android-Player haben keine GPU-Timestamps). 32 × 64 `sparse` 38,7 → 11,3 ms, 8 × 64 `sparse` 10,3 → 3,7 ms; im dichten Fall 5–8 % langsamer. Ergebnisse: [Performance-Load-Scenes-2026-12.md](Documentation/Editor/Performance-Load-Scenes-2026-12.md#gfx-009-funkelighting2d-fullscreen-lighting).

**Offener Folgepunkt:** Wenn jedes Licht jeden Occluder erreicht, bleibt das Pixel 9a weit von interaktiv entfernt: 32 × 64 `dense` ≈ 360 ms pro Frame, 8 × 64 ≈ 90 ms. Das braucht eine andere Maßnahme (z. B. Beleuchtung in reduzierter Auflösung) und eine neue Messung, möglichst mit stabiler USB-Verbindung und allen 6 Durchgängen.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Lighting2D/src/LightingShader.hpp`
- `Funke-PackageRegistry:packages/Funke.Lighting2D/Examples/create_showcase.py`
- `Funke-PackageRegistry:packages/Funke.Lighting2D/Tests/verify_screenshots.py`

**Anweisungen:**

1. Erweitere die vorhandene Showcase-Szene um Auflösung, Licht-/Occluderzahl und Schattenüberlappung als Parameter.
2. Erfasse GPU-Zeit für 0/1/8/32 Lichter und 0/8/64 Occluder auf mindestens einem Desktop und einem verfügbaren schwächeren Zielgerät.
3. Wähle anhand der Messung genau eine begrenzte Verbesserung wie bessere Lichtrechtecke, Occluder-Vorauswahl oder niedrigere Beleuchtungsauflösung.
4. Vergleiche Bilder und Framezeit bei derselben Last; kennzeichne nicht verfügbare Geräte als ungeprüft.

**Abnahme:**

- [x] Ergebnisse enthalten Hardware, Treiber/API, Auflösung, Commit und Warmup. (Engine 9cad085a mit lokalen Änderungen, Paket-Basis 55b80a1 plus Änderung; Hashes der Paket-DLLs und APKs in den Rohdaten.)
- [x] Die Verbesserung erhält Schatten- und UI-Ergebnis innerhalb einer beschriebenen Toleranz. (Toleranz 0: alle 72 Desktop-Bildpaare pixelgleich, inklusive unbeleuchtetem UI; auf dem Telefon kein Bildvergleich.)
- [x] Mobile/Web werden nur als geprüft markiert, wenn dort tatsächlich ein Lauf stattfand. (Android geprüft mit 4 von 6 geplanten Durchgängen; iOS und Web ungeprüft.)

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/src/LightingShader.hpp#L21-L59) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/README.md)

<a id="task-gfx-010"></a>

### GFX-010 – Polygonale 2D-Schattenwerfer ergänzen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Polygon-Occluder mit 3–16 Punkten in Funke.Lighting2D; einfache konkave Polygone werden unterstützt, selbstschneidende mit Diagnose abgelehnt, Rechtecke bleiben unverändert lesbar. Bildvergleich gegen eine unabhängige Referenz ohne Abweichung. Paketquelle in Funke-PackageRegistry, noch nicht veröffentlicht. [2D-Beleuchtung](Documentation/Engine-Core/Lighting-2D.md)

**Ausgangslage:** Der bestehende Occluder ist rechteckig. Freie Polygone sind ausdrücklich nicht unterstützt.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Lighting2D/include/Lighting2DComponents.hpp`
- `Funke-PackageRegistry:packages/Funke.Lighting2D/src/LightingShader.hpp`
- `Funke-PackageRegistry:packages/Funke.Lighting2D/src/PackageEntry.cpp`

**Anweisungen:**

1. Definiere einen versionierten Polygon-Occluder mit begrenzter Punktzahl und einem klaren Vertrag für konkave oder selbstschneidende Polygone.
2. Ergänze Datenvalidierung, Serialisierung, Inspector, Gizmo und C#-Binding.
3. Implementiere Segment-/Polygon-Schatten im bestehenden Beleuchtungsraum und beachte Rotation, negative Skalierung und Licht innerhalb des Polygons.
4. Ergänze visuelle Fälle für konvexe und unterstützte konkave Formen sowie fehlerhafte Eingaben.

**Abnahme:**

- [x] Unterstützte Polygone erzeugen reproduzierbare passende Schatten.
- [x] Nicht unterstützte Polygonformen führen zu einer Diagnose statt zu Absturz oder unklarer Darstellung.
- [x] Alte rechteckige Occluder bleiben lesbar und funktionsfähig.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/src/LightingShader.hpp)

<a id="task-gfx-011"></a>

### GFX-011 – Weiche Schatten als optionale Qualitätsstufe implementieren

**Komplexität:** K3 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [GFX-009](#task-gfx-009)

**Ausgangslage:** Lighting2D bietet harte Schatten. Eine weiche Variante wäre eine Erweiterung; der bestehende schnelle Pfad sollte erhalten bleiben.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Lighting2D/src/LightingShader.hpp`
- `Funke-PackageRegistry:packages/Funke.Lighting2D/Source/Lighting2D.cs`

**Anweisungen:**

1. Definiere Lichtquellengröße, Qualitätsstufen und ein begrenztes Samplingbudget.
2. Implementiere eine optionale Softshadow-Approximation mit stabiler räumlicher Abtastung.
3. Behalte Hard-Shadows als abschaltbaren Referenz- und Low-End-Pfad.
4. Miss zusätzliche GPU-Kosten und prüfe Bewegung, Kontaktschatten sowie Halbtransparenz.

**Abnahme:**

- [ ] Qualitätsstufen bewirken nachvollziehbare Bild-/Leistungsunterschiede.
- [ ] Kein temporales Flackern in einer definierten Kamerafahrt.
- [ ] Hardshadow-Ausgaben bleiben bei ausgeschalteter Erweiterung unverändert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/src/LightingShader.hpp)

<a id="task-gfx-012"></a>

### GFX-012 – Normalmaps in den 2D-Beleuchtungspfad integrieren

**Komplexität:** K3 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Voraussetzungen:** Passende Renderer- und Paketbuilds für GPU-Vergleiche auf den Zielplattformen.

**Ausgangslage:** Der aktuelle Effekt beleuchtet ein bereits zusammengesetztes Weltbild auf einer Ebene; pro Sprite stehen dort keine Oberflächennormalen zur Verfügung. Normalmaps erfordern deshalb zusätzliche Renderdaten und sind kein kleiner Shaderpatch.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Lighting2D/src/LightingShader.hpp`
- `Funke:Funke-Engine/src/Graphics/Renderer2D.cpp`
- `Funke:Funke-Engine/src/Graphics/Material.hpp`

**Anweisungen:**

1. Lege Normalmap-Konvention, Fallback-Normale, Licht-Höhe und Verhalten bei Sprite-Flips/Rotation/Skalierung fest.
2. Erweitere Sprite-Materialien und Renderattachments um die notwendigen Normaldaten, ohne Screen-Space-UI zu beleuchten.
3. Passe den Lighting2D-Pass und Paket-/ABI-Vertrag an.
4. Prüfe Atlasslices, halbtransparente Sprites, überlappende Ebenen und fehlende Normalmaps.
5. Miss Speicherbandbreite und GPU-Kosten gegen den bisherigen Farbpass.

**Abnahme:**

- [ ] Ein Test-Sprite reagiert abhängig von seinen Normalen korrekt auf die Lichtposition.
- [ ] Rotation/Flip des Sprites drehen die Normalen konsistent.
- [ ] Bestehende Projekte ohne Normalmap behalten einen definierten kompatiblen Fallback.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Lighting2D/src/LightingShader.hpp)

<a id="task-gfx-013"></a>

### GFX-013 – Lichtmasken und selbstleuchtende Ausschlüsse für 2D einführen

**Komplexität:** K3 · **Status:** implementiert unter Windows; Mobil/Web und Release offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Stand 14.12.2026:** 16 Lichtlayer (`Light2D.Layers`) und die neue Paketkomponente `LightReceiver2D` (Layer, Emission 0–1) für Sprites, Tilemaps, Terrain, Welttext, Partikel und 2D-Meshes. Die Engine trägt je Instanz einen 24-Bit-Surface-Tag und schreibt nur auf Anforderung eines Szeneneffekts (`WantsSurface`) zwei zusätzliche Ziele (Emission, Lichtgruppen); ohne abweichende Receiver entstehen keine Kosten. Der Lichtpass rechnet `(Farbe − Emission)·Beleuchtung + Emission`. Ambient und Occluder ignorieren Layer. Alte Szenen rendern pixelgleich (Vergleich alter/neuer Paketstand). Belege: Engine 1192, Editor 339, Paket-Harness 11/11, Showcase-Lauf mit Screenshotprüfung (überlappende Receiver, halbtransparentes Glas, gleiche Ergebnisse bei umgekehrter Zeichenreihenfolge, UI unverändert). Paket im Registry-Klon, uncommittet; `Funke.Tilemap2D` braucht jetzt die neue Engine-API, Versionssprung offen. Offen: Android/iOS/Web, GPU-Kosten der Zusatzziele, Welt-UI-Canvases schreiben keine Surface-Ziele.

**Abhängigkeiten:** [GFX-012](#task-gfx-012)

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

<a id="task-gfx-028"></a>

### GFX-028 – Weitere Box2D-Jointtypen als klar abgegrenzte Komponenten exponieren

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Distance Joint 2D und Wheel Joint 2D mit Inspector, Serialisierung und C#-API; Spawn, Save/Load, Body-Rebuild und Destroy sind getestet. Weiterhin fehlende Jointtypen sind dokumentiert. Bolt-Wrapper fehlen noch. [Physik 2D](Documentation/Engine-Core/Physics-2D.md)

**Ausgangslage:** Revolute, Prismatic und Weld sind bereits vorhanden. Andere Jointtypen werden nicht über die eingebauten Komponenten angeboten.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics/Joints2D.cpp`
- `Funke:Funke-Engine/src/Components/Physics/Joint2DComponents.hpp`
- `Funke:Funke-Engine/src/Scene/BuiltInComponentRegistrationPhysics.cpp`

**Anweisungen:**

1. Wähle für den ersten Ausbau Distance- und Wheel-Joint aus der tatsächlich eingebundenen Box2D-Version.
2. Ergänze Komponente, Lifecycle, native Bindings, C#-API, Inspector und versionierte Serialisierung.
3. Behandle fehlende/zerstörte Connected Bodies und Body-Rebuilds im selben Vertrag wie bestehende Joints.
4. Expose nur unterstützte Motor-/Limit-/Springparameter mit eindeutigen Einheiten.
5. Ergänze dynamische Verhaltenstests für Pendel/Seilabstand und Federung.

**Abnahme:**

- [x] Die ausgewählten Jointtypen funktionieren nach Spawn, Save/Load und Body-Rebuild.
- [x] Destroy eines beteiligten Bodys hinterlässt keinen ungültigen Joint.
- [x] Weitere weiterhin fehlende Jointtypen werden konkret dokumentiert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/Physics-2D.md#L39-L72) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Physics/Joints2D.cpp)

<a id="task-gfx-032"></a>

### GFX-032 – Fixed-, Hinge- und Distance-Joints für 3D exponieren

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Fixed Joint 3D, Hinge Joint 3D und Distance Joint 3D auf Jolt mit Inspector, Serialisierung, C#-API (Interop 75) und Gizmos; ungültige Partner erzeugen eine Warnung. Bruchkräfte und Ragdolls bleiben als nicht vorhanden dokumentiert. [Physik 3D](Documentation/Engine-Core/Physics-3D.md)

**Ausgangslage:** Die 3D-Integration stellt bislang keine Joints bereit, obwohl der verwendete Physikbackend entsprechende Funktionen besitzt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp`
- `Funke:Funke-Engine/src/Scene/BuiltInComponentRegistrationPhysics3D.cpp`
- `Funke:Funke-Engine/src/Scripting/ScriptBindingsPhysics3D.cpp`

**Anweisungen:**

1. Lege zunächst drei gemeinsame Jointkomponenten samt ConnectedBody-/Anchor-Vertrag fest.
2. Erzeuge und entferne die Jolt-Constraints im sicheren Physik-Lifecycle.
3. Ergänze Inspector, Binding, Serialisierung und Debug-Gizmos einschließlich eindeutiger Winkel-/Längeneinheiten.
4. Behandle Body-Rebuild, fehlende Partner, Szenenwechsel und Play/Stop.
5. Teste Türscharnier, starre Verbindung und Distanzbegrenzung physikalisch.

**Abnahme:**

- [x] Alle drei Joints reagieren nach Save/Load und Body-Rebuild korrekt.
- [x] Ungültige Partner verursachen Diagnose statt Crash.
- [x] Break-/Motor-/Ragdollfunktionen werden nur dann als vorhanden markiert, wenn sie tatsächlich umgesetzt wurden.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/Physics-3D.md#L98-L101) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp)

<a id="task-gfx-040"></a>

### GFX-040 – Beleuchtete und depth-weiche 3D-Billboard-Partikel ergänzen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Particle System 3D hat die Optionen Lit und Soft Fade Distance (MSAA und Render Scale geprüft); ohne beide bleibt der bisherige Pfad. [3D](Documentation/Engine-Core/3D.md)

**Ausgangslage:** 3D-Partikel sind derzeit unbeleuchtete Billboards. Lit- und Soft-Depth-Fade-Modi fehlen ausdrücklich.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Engine/src/Components/Graphics/ParticleSystem3DComponent.hpp`
- `Funke:Funke-Engine/src/Graphics/Shader.cpp`

**Anweisungen:**

1. Ergänze separate optionale Einstellungen für Lichtempfang und Soft-Particle-Distanz.
2. Stelle den Partikelshadern die nötigen Lichtdaten und lesbaren Scene-Depth bereit.
3. Behandle MSAA-Depth, RenderScale und 2D-/UI-Komposition korrekt.
4. Prüfe Boden-/Wanddurchdringung, nahe Kamera und halbtransparente Partikel.
5. Miss zusätzliche GPU-Kosten und erhalte den bisherigen Unlit-Pfad.

**Abnahme:**

- [x] Soft-Partikel blenden an Opaque-Geometrie weich aus.
- [x] Lit-Partikel reagieren auf die dokumentierten Lichttypen.
- [x] Unlit ohne Soft Fade bleibt optisch und leistungsseitig nahe dem bisherigen Pfad.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L179-L179) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L270) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Renderer3D.cpp#L2773-L2834)

<a id="task-gfx-041"></a>

### GFX-041 – Stretched-Billboards und Mesh-Partikel als explizite Rendermodi ergänzen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Ergebnis 14.12.2026:** Billboard bleibt Standard. Stretched Billboard und instanzierte Mesh-Partikel sind versioniert. Die GPU-Prüfung deckt Kamerarollung, Stillstand, schnelle Partikel, unterschiedliche Größen, Rand-Culling sowie Alpha und Additive ab. [3D-Partikel](Documentation/Engine-Core/3D.md#particles)

**Ausgangslage:** Partikel werden kameraorientiert als Billboards gezeichnet; Stretched- und Mesh-Partikel sind nicht vorhanden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Components/Graphics/ParticleSystem3DComponent.hpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`

**Anweisungen:**

1. Füge einen versionierten RenderMode sowie Stretch-/Meshasset-Felder hinzu.
2. Implementiere geschwindigkeitsorientierte Billboards mit stabilem Verhalten bei Geschwindigkeit null.
3. Implementiere instanziertes Mesh-Rendering mit begrenztem Material-/Drawbudget.
4. Passe Culling-Bounds, Shadow-/Lighting-Vertrag und Alpha-/Additive-Sortierung an.
5. Prüfe drehende Kamera, schnelle Partikel und unterschiedliche Meshgrößen.

**Abnahme:**

- [x] Die drei Rendermodi sind klar getrennt und serialisieren korrekt.
- [x] Partikel verschwinden bei Stretch/Rotation nicht durch zu kleine Bounds.
- [x] Alte Partikelsysteme behalten Billboard als Default.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Components/Graphics/ParticleSystem3DComponent.hpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L270)

<a id="task-gfx-048"></a>

### GFX-048 – glTF-Szenenstruktur, Kameras und unterstützte Lichter optional als Prefab importieren

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Ergebnis 14.12.2026:** Separater Prefabimport für statische glTF- und GLB-Szenen mit lokalen Transformationen, geteilten Meshes und inaktiven Kameras und Lichtern. Native Tests sowie Bildprüfung mit zwei Instanzen im Windows-Editor und in der Projekt-Runtime bestanden. [Szenenimport](Documentation/Engine-Core/3D.md#static-gltf-scenes)

**Abhängigkeiten:** [GFX-017 (erledigt)](Documentation/Engine-Core/3D-Asset-Workflow-Verification.md)

**Voraussetzungen:** Zusätzlich native Importtests und Editor-/Runtime-Smokes.

**Ausgangslage:** Der aktuelle Meshimport führt glTF-Geometrie zusammen und ignoriert Kameras/Lichter. Ein separater vollständiger Szenen-/Prefabimport ist dadurch nicht belegt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/MeshAsset.cpp`
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`

**Anweisungen:**

1. Trenne den bisherigen Meshasset-Import vom optionalen Scene-/Prefabimport.
2. Erhalte Nodehierarchie und lokale Transformwerte sowie wiederverwendete Mesh-/Materialreferenzen.
3. Importiere orthografische/perspektivische Kameras und eine klar benannte unterstützte Light-Extension.
4. Verhindere, dass importierte Kameras ungefragt die aktive Spielkamera ersetzen.
5. Prüfe verschachtelte Nodes, mehrere Instanzen eines Meshes und nicht unterstützte Extensions.

**Abnahme:**

- [x] Das importierte Prefab erhält die dokumentierte glTF-Hierarchie und Transformationen.
- [x] Kameras und unterstützte Lichter können anschließend gezielt aktiviert werden.
- [x] Der bestehende einfache Meshimport bleibt verfügbar.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L61-L65) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/MeshAsset.cpp)

<a id="task-gfx-050"></a>

### GFX-050 – Picking bei Vertex-Displacement präzisieren und die Bounds-Approximation sichtbar machen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Editor-Klicks auf `fn vertex`-Meshes nutzen einen nicht blockierenden GPU-Oberflächenpick; Bounds bleiben gekennzeichneter Fallback, fehlendes oder zu kleines `@displacement` wird gewarnt. [Custom Shaders](Documentation/Engine-Core/Custom-Shaders.md)

**Abhängigkeiten:** [QAL-006](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Voraussetzungen:** Zusätzlich GPU-/Editor-Bildtests und native Buildzeit.

**Ausgangslage:** Editor-Picking führt den Vertexshader nicht aus, sondern erweitert Meshbounds anhand @displacement. Ohne deklarierte Displacementgrenze werden entsprechend veränderte Meshes nicht gecullt.

**Dateien und Einstiegspunkte:**

- `Funke:Github-Docs/Documentation/Engine-Core/Custom-Shaders.md`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Editor/src`

**Anweisungen:**

1. Erstelle ein Mesh mit deutlich bewegter Shaderoberfläche und dokumentiere den heutigen Unterschied zwischen sichtbarer Oberfläche und CPU-Picking.
2. Biete für betroffene Materialien einen GPU-ID-/Depth-Pickingpfad an, der denselben Vertex- und gegebenenfalls Alpha-Test ausführt.
3. Erhalte Bounds-Picking als günstigen Fallback und kennzeichne dessen Approximationsgrenze.
4. Diagnostiziere fehlende oder offensichtlich zu kleine @displacement-Angaben ohne unbekannte Shaderbewegung als sicher begrenzt zu behaupten.
5. Prüfe Pixel an ursprünglicher und verschobener Oberfläche, deformierte Schatten sowie Viewportskalierung.

**Abnahme:**

- [x] Der neue Pfad wählt im Referenzfall die tatsächlich sichtbare deformierte Oberfläche.
- [x] GPU-Readback blockiert nicht unbeschränkt den Editor.
- [x] Fallback und Cullingvertrag bleiben ausdrücklich dokumentiert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/Custom-Shaders.md#L159-L176) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/Custom-Shaders.md#L326-L330)

<a id="task-gfx-051"></a>

### GFX-051 – Vier feste Custom-Effect-Slots zu einer validierten geordneten Effektliste erweitern

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Ergebnis 14.12.2026:** Versionierte Liste mit bis zu 16 Einträgen, Aktivierung und Reihenfolge im Inspector und in C#. Alte Viererlisten, ungültige Daten und das Limit sind getestet. Zwei GPU-Ansichten bestätigen fünf bzw. vier aktive Pässe. Auch der eigenständige sRGB-Test beendet sich nach Freigabe der Shader mit Exitcode 0. [Postprocessing](Documentation/Engine-Core/Custom-Shaders.md#postprocess)

**Abhängigkeiten:** [QAL-006](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Voraussetzungen:** Zusätzlich native/managed Builds und gezielte GPU-Regression.

**Ausgangslage:** PostProcessing2DComponent speichert CustomEffects als std::array<uint64_t,4>. Das begrenzt die Kette benutzerdefinierter Posteffekte auf vier Slots.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Components/Graphics/PostProcessing2DComponent.hpp`
- `Funke:Funke-Engine/src/Graphics/PostProcessing/PostProcessor.cpp`
- `Funke:Funke-ScriptCore/Source/Funke/Graphics/PostProcessing2D.cs`

**Anweisungen:**

1. Definiere eine geordnete versionierte Liste mit einem sinnvollen konfigurierten Sicherheitsbudget statt einer unbegrenzten Kette.
2. Migriere alte Vier-Slot-Daten kompatibel und aktualisiere native/verwaltete Interoprepräsentation.
3. Ergänze Editor-Reorder, Add/Remove, Aktivierung und klare Fehlermeldungen für falsche Shadertargets.
4. Plane Ping-Pong-Targets wiederverwendbar und verhindere Lesen und Schreiben derselben Texture im selben Pass.
5. Teste 0, 1, 4, 5 und Budget+1 Effekte sowie zwei Kameraviews.

**Abnahme:**

- [x] Fünf unterstützte Effekte laufen nachweislich in der angegebenen Reihenfolge.
- [x] Alte Szenen rendern nach Migration identisch.
- [x] Ungültige/zu große Ketten werden kontrolliert behandelt und nicht still abgeschnitten.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Components/Graphics/PostProcessing2DComponent.hpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/PostProcessing/PostProcessor.cpp)

<a id="task-gfx-054"></a>

### GFX-054 – Animationsbindungen gegen Umbenennen und gleichnamige Kinder absichern

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** Aus der Prüfung der externen Bewertung vom 16.12.2026 (Arbeitsstand nach `700a8ac3`), per Codelektüre bestätigt, nicht reproduziert.

**Ausgangslage:** Transform- und Komponenten-Tracks lösen ihr Ziel über Namenpfade auf (`ResolvePathImpl`). Umbenennen eines Kindes bricht die Bindung, und bei gleichnamigen Geschwistern gewinnt der erste Treffer. Importierte Skelette mit eigener Bindung sind davon nicht pauschal betroffen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Animation/AnimationBinding.cpp`
- `Funke:Funke-Engine/src/Animation/AnimatorRuntime.cpp`
- `Funke:Funke-Editor/src/Gui/AnimationWindow.cpp`

**Anweisungen:**

1. Entscheide zwischen stabilen Bindungskennungen im Clip und einer Referenzaktualisierung beim Umbenennen im Editor; begründe die Wahl mit dem Clip-Format und geteilten Clips.
2. Melde mehrdeutige Pfade (gleichnamige Geschwister) im Editor und in `funke validate`.
3. Halte bestehende Clips ladbar.

**Abnahme:**

- [ ] Umbenennen eines animierten Kindes im Editor lässt die Animation weiterlaufen oder meldet die gebrochene Bindung sofort.
- [ ] Gleichnamige Geschwister erzeugen eine Warnung statt einer stillen Auswahl.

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

<a id="task-mem-004"></a>

### MEM-004 – Beabsichtigte Allocator-Retention von wachsenden Leaks unterscheiden

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Ergebnis 14.12.2026:** Windows Debug hatte in Zyklus 2 und 6 jeweils 2.083 Blöcke mit 106.582 Bytes. Nach Shutdown blieben 0 Live-Blöcke und 280 Bytes Verwaltung. Unter Linux blieben 136 Bytes. Die vollständige Linux-Engine-Suite mit LeakSanitizer bestand alle 1.151 aktivierten Tests ohne Befund. [Speicherprüfungen](Documentation/Editor/Memory-Lifecycle-Verification.md)

- [x] `EngineShutdownRetentionProbe` in einem Windows-Debug-Build (`FNK_TRACK_MEMORY`) ausführen und prüfen, dass `LiveAllocations`/`LiveBytes` nach dem Warm-up nicht wachsen. Die vollständige Engine-Testsuite unter Linux-LeakSanitizer mit einem aktuellen Linux-Build ausführen.

**Abnahme:**

- [x] Verbleibende Verwaltungsdaten nach vollständigem Engine-/Projekt-Shutdown in Bytes quantifizieren. Wiederholte Lebenszyklen und späte konkurrierende Zugriffe unter Linux-LeakSanitizer prüfen. Der Windows-Editor-Mischlauf mit 120 Zyklen erfüllte bereits das Speicherbudget. [Speicherprüfungen](Documentation/Editor/Memory-Lifecycle-Verification.md).

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Core/Memory.cpp`
- `Funke:Tests/Funke-Engine-Tests/src/ApplicationLifecycleTests.cpp`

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

<a id="task-perf-15"></a>

### PERF-15 – Native Allokationen den gemessenen Frames zuordnen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2

**Ergebnis 13.12.2026:** Native Heap-Profile für Material, UI, Dispatch und Laden mit Anzahl, Bytes, Aufrufstellen und Frame-Zuordnung über `FUNKE_HEAP_TRACE` (ohne Adminrechte); Managed-/GC-Daten getrennt. Ursache von 0x80070005 dokumentiert. Die Allocator-Retention liegt bei MEM-004. [Messungen](Documentation/Editor/Performance-Remaining-2026-11.md#perf-15-and-perf-16-evidence-still-unavailable)

- [x] Für Material, UI, Dispatch und Laden kurze native Heap-Profile mit Anzahl, Bytes und Aufrufstellen aufnehmen. Spitzen mit vorhandenen Frames und Phasen korrelieren, Managed-/GC-Daten getrennt ausweisen. Der frühere Windows-Aufnahmeversuch endete mit 0x80070005. [Messungen und Erfassungsgrenzen](Documentation/Editor/Performance-Remaining-2026-11.md#perf-15-and-perf-16-evidence-still-unavailable).
- [x] Für die abschließende Allocator-Retention [MEM-004](#task-mem-004) verwenden.

<a id="task-prf-004"></a>
<a id="task-perf-16"></a>

### PERF-16 – Regressionsschwellen auf kontrollierter CPU-/GPU-Hardware kalibrieren

**Komplexität:** K3 · **Status:** Restabnahme offen · **Priorität:** P2

Hier ist die verbleibende Schwellenprüfung aus PRF-004 zusammengeführt. Der CI-Trend auf gemeinsam genutzter Hardware und die Erkennung eines künstlichen Rückschritts sind belegt. [Messvertrag](Documentation/Editor/Benchmark-Results.md) · [Prüfstand](Documentation/Editor/Performance-Remaining-2026-11.md#perf-15-and-perf-16-evidence-still-unavailable).

- [ ] Die Referenzfälle aus [PRF-002](#task-prf-002) auf einem kontrollierten Runner wiederholen. Build, Workload, Treiber und Geräteklasse binden, Rohdaten und Streuung auswerten.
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

<a id="task-prf-002"></a>

### PRF-002 – Drei reproduzierbare Lastszenen und einen belastbaren Ausgangswert erzeugen

**Komplexität:** K3 · **Status:** erledigt (Desktop; ein kontrollierter Runner steht unter dem Folgepunkt weiter unten aus) · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Abhängigkeiten:** PRF-001 (erledigt; siehe Vertragsdokumentation)

**Voraussetzungen:** Reproduzierbare GPU-Lastfälle, Warmup und Wiederholungen auf identifizierter Hardware.

**Ausgangslage:** Für Sprites, 3D-Views und animierte Modelle liegen [Messungen mit definierten Grenzen](Documentation/Editor/Performance-Remaining-2026-11.md) vor. Für die drei Lastszenen vorhandene Fixtures, Rohdaten und Geräteidentitäten zuerst abgleichen. Fehlende Laststufen und gemeinsame FunkeBench-Berichte ergänzen.

**Stand 11.12.2026:** `scripts/benchmarks/performance/RunLoadScenes.py` (Fixture `load-scenes/`, Tests `scripts/ci/test_load_scenes.py`) erzeugt `Sprites2D` 1.000/10.000/40.000, `Lit3D` 250/1.000/4.000 (8 Punktlichter, mittlere Schatten) und `Animated3D` 16/64/256 (Worm.glb, Clip `Wiggle`); je Stufe ein Prozess, 120 Warmup- und 600 Messframes, 5 Wiederholungen in wechselnder Reihenfolge, FunkeBench-CSV plus v1-Sidecar, Speicher und Screenshot. Zwei vollständige Captures auf Ryzen 9 7900X / RX 7800 XT (D3D12, Treiber 32.0.32029.2010), gebunden an `CaptureBuild.py`-Manifest von 9cad085a (dirty); `Compare.py` A gegen B: `passed` für CPU und GPU. Dabei gefunden und behoben: Dawns `timestamp_quantization` rundete alle GPU-Zeiten auf 65,536 µs (`WebGPUApi.cpp`). Ergebnisse und Flaschenhälse: [Performance-Load-Scenes-2026-12.md](Documentation/Editor/Performance-Load-Scenes-2026-12.md). Lauf auf gemeinsam genutztem Entwicklungsrechner, kein kontrollierter Ausgangswert.

**Dateien und Einstiegspunkte:**

- `Funke-AssetLibrary:index.json`
- `Funke:Funke-Engine/src/Graphics/Renderer2D.cpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Engine/src/Profiling/GpuTimer.cpp`

**Anweisungen:**

1. Verwende FunkeBench weiter und ergänze deterministische Szenen für viele Sprites/Tiles, beleuchtete 3D-Geometrie und animierte Charaktere.
2. Wähle mindestens drei Laststufen pro Szene und halte Anzahl, Materialvielfalt, Lichtanzahl, Animation und Sichtbarkeit konstant.
3. Führe Warmup und mehrere Wiederholungen mit derselben Buildkonfiguration aus; speichere Rohdaten, nicht nur den besten Lauf.
4. Erfasse CPU-/GPU-Limit, Frameverteilung und Speicher; ergänze einen Screenshot als Beleg, dass die erwartete Arbeitsmenge sichtbar ist.
5. Berichte Ergebnisse und Flaschenhälse ohne pauschale Vergleiche zu anderen Engines mit abweichendem Workload.

**Abnahme:**

- [x] Jeder Lauf ist mit Konfiguration und Rohdaten wiederholbar. (Eingefrorene Player-Binärdateien, Build-Manifest, Projekt- und Szenenhashes, Roh-Frame-Traces je Wiederholung.)
- [x] Median/P95/P99 und Speichermessung sind vorhanden oder ausdrücklich nicht verfügbar. (Private und Managed MB je Lauf; GPU-Zeit aus Timestamps.)
- [x] Leere oder falsch konfigurierte Szenen bestehen den Benchmark nicht unbemerkt. (Szenen-Checkpoint, einfarbiger Screenshot, kurzer Trace, Fehlerlog; Negativlauf mit statischem Modell abgelehnt.)

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-AssetLibrary/blob/555cc0fdae1f015fba9517ee197260c11a7bf403/index.json) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Renderer3D.cpp)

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

<a id="task-gfx-055"></a>

### GFX-055 – Szenenfarbe und Szenentiefe in Shadern transparenter Oberflächen lesbar machen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** Nutzerbericht (Ozean-/Strandszene, 18.12.2026)

**Ergebnis 18.12.2026:** Direktive `// @sceneInputs` für Mesh3D mit `@blend Alpha`/`Additive` (sonst Validierungsfehler); `sampleSceneColor`, `sampleSceneDepth`, `sceneWorldPosition`, `sceneDepthDifference`, `hasSceneInputs`. Solche Flächen zeichnen nach allen anderen Meshes in einem eigenen Pass; die Kopie (MSAA-Resolve bzw. Blit) entsteht nur, wenn ein solches Material sichtbar ist (`Renderer3DSceneInputs.cpp`). Geprüft mit Doctests (16/16 Shader-Tests), Laufzeit-Screenshots (MSAA 4× und FXAA) und im Strandprojekt (Brechung, Unterwasserteile schwimmender Objekte nach eigener Tiefe). Nicht geprüft: Web/Mobile-Texturbudget. Grenze: Kameras ohne Offscreen-Ziel (kein AA, kein Postprocessing) liefern `hasSceneInputs() == false`. [Custom Shaders](Documentation/Engine-Core/Custom-Shaders.md#reading-the-scene-behind-sceneinputs)

**Ausgangslage:** `sampleSceneDepth(uv)` und `sceneWorldPosition(uv, depth)` gibt es nur in PostProcess-Shadern einer Camera 3D. Ein Mesh3D-Shader auf einer transparenten Oberfläche (Wasser, Glas, Eis) kann weder die bereits gezeichnete opake Szene noch deren Tiefe lesen (`funke-shader-targets`: „No access to … the depth buffer outside Camera 3D post effects“). Echte Brechung und echtes Depth Fade sind damit nicht möglich. Im Ozeanprojekt wurde die Wassertiefe deshalb aus einer eigenen Meeresbodenfunktion berechnet. Folge: Der Unterwasserteil eines schwimmenden Objekts wird nach der Tiefe des Meeresbodens darunter eingefärbt, nicht nach seiner eigenen Tiefe.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp` (Opaque- und Transparent-Pass)
- `Funke:Funke-Engine/src/Graphics/Renderer3DResources.cpp` (Rendertargets, Bind Groups)
- `Funke:Funke-Engine/src/Graphics/Shader.cpp` (Shader-Prelude, Hilfsfunktionen je Target)
- `Funke:Github-Docs/Documentation/Engine-Core/Custom-Shaders.md`, Skill `funke-shader-targets`

**Anweisungen:**

1. Nach dem Opaque-Pass (vor dem Transparent-Pass) Farbe und Tiefe der Szene in eigene Texturen kopieren, aber nur, wenn in diesem Frame mindestens ein transparentes Material sie anfordert (Shader-Direktive, z. B. `@sceneColor`/`@sceneDepth`). Ohne Anforderung keine Kopie und keine Mehrkosten.
2. Im Mesh3D-Target `sampleSceneColor(uv)`, `sampleSceneDepth(uv)` und `sceneWorldPosition(uv, depth)` anbieten, mit derselben Konvention wie im PostProcess-Target. Dazu eine Hilfsfunktion für die lineare Tiefendifferenz zwischen Fragment und Szene (Depth Fade, Uferschaum, weiche Schnittkanten).
3. Festlegen und dokumentieren: Die Kopie enthält nur Opakes; transparente Flächen sehen einander nicht. Opake Shader erhalten die Funktionen nicht (Validierungsfehler mit klarer Meldung).
4. MSAA 4×: die Kopie aus dem aufgelösten Bild bzw. der aufgelösten Tiefe nehmen und die Auflösung der Tiefe festlegen (min/max/Sample 0). Auf Web und Mobile das Texturbudget je Target prüfen.
5. Beispielshader (Wasser mit Brechung und Depth Fade) in Doku und Skill; Fall des schwimmenden Objekts als Referenzszene.

**Abnahme:**

- [x] Eine Wasserfläche bricht den Meeresboden und die Unterwasserteile schwimmender Objekte sichtbar (Screenshot).
- [x] Depth Fade färbt einen schwimmenden Körper nach seiner eigenen Tiefe, nicht nach der Bodentiefe.
- [ ] Eine Szene ohne solches Material zeigt keine zusätzliche Kopie und keine messbaren Mehrkosten (GPU-Zeit, Frame-Trace).
- [x] Doctest/Shader-Validierung: Funktion in opakem Shader → Fehler; mit MSAA und ohne läuft der Shader.

<a id="task-gfx-058"></a>

### GFX-058 – Ambient Occlusion als Qualitätsstufe in den 3D-Renderer aufnehmen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** durch Test belegt

**Stand 18.12.2026:** `GraphicsSettings::AmbientOcclusion` (Off/Low/High, Standard Off) mit Radius und Intensität als Projekteinstellung (`ambientOcclusion*` in `project.json`, Project Settings → Graphics → 3D Rendering, `RenderSettings.AmbientOcclusion*` in C# und C++, Interop-Layout +2 Slots). `Renderer3DAmbientOcclusion.cpp`: schlanker Prepass der opaken Draws in halber Auflösung (R32F-Sichttiefe, RGBA8-Weltnormale; Custom-Shader über neue `vs_ao`/`fs_ao`-Einstiegspunkte des Mesh3D-Templates, also mit `fn vertex`), GTAO (Low 2×4, High 3×8 Schritte je Seite) und 4×4-tiefenbewusster Blur über ein festes Muster (stabil bei Kamerabewegung: Subpixel-Verschiebung ändert die AO-Karte im 99. Perzentil um ≤ 1 LSB). Gruppe 0 Binding 6 reicht das Ergebnis an `mesh`-WGSL und Mesh3D-Prelude; angewandt nur auf Ambient/Sky-Ambient (Multi-Bounce, Specular Occlusion), mit glTF-`occlusionTexture` per Minimum kombiniert (die Map wurde schon unterstützt). Custom-Shader lesen `in.ambientOcclusion`. Bei Off läuft kein Pass. Belege: Testszene `bin-int/_agent/AoTest` (Loch, Kisten, Kugel, Säule, `Evidence/`), Kopie der Strandszene mit `sand.dig` (Loch und Kontaktstellen werden dunkler, `Evidence/beach-*`), Off pixelgleich zur Shaderfassung ohne AO (0 abweichende Pixel), Doctests „Graphics settings keep ambient occlusion off…“, Projekt-Roundtrip, GPU-Test „GPU ambient occlusion darkens the crease…“, xUnit-Roundtrip. Kosten in [3D.md](Documentation/Engine-Core/3D.md#ambient-occlusion): RX 7800 XT 1080p Low 0,10 ms / High 0,23 ms (+0,025 ms im Mesh-Pass); Pixel 9a 2424×1080 GPU-Busy je Frame Off 6,4 ms, Low 9,4–9,7 ms, High 9,7 ms (Perfetto `gpu.renderstages`, debugfähiges APK; Android-Builds haben keinen GPU-Timer). Grenzen: bildschirmbasiert, transparente Flächen ohne AO, Strand-`Sand.wgsl` addiert eigenes Bounce-Licht als `emissive`, das ohne `* in.ambientOcclusion` unverdeckt bleibt.

**Ausgangslage:** Der 3D-Renderer kennt Ambient (Farbe des Hauptlichts plus hemisphärisches Sky-Ambient), aber keine Umgebungsverdeckung. Verschattete Bereiche wie das Innere eines gegrabenen Lochs bekommen das volle Himmelsambient und wirken flach und blau. Ein PostProcess-Shader kann AO nur grob nachbauen: Ihm fehlen Normalen, und er wirkt auf die fertige Farbe statt nur auf das Ambient.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`, `Renderer3DResources.cpp`
- Standard-PBR im Shader-Prelude (`Funke:Funke-Engine/src/Graphics/Shader.cpp`)
- Camera3D-/Post-Processing-Einstellungen (Serialisierung, Inspector, C#-Wrapper)
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md` (Abschnitt Ambient)

**Anweisungen:**

1. Prüfen, ob Tiefe und Normalen schon in einem Prepass vorliegen; sonst einen schlanken Depth-/Normal-Prepass einführen, der nur bei aktivem AO läuft.
2. Ein bewährtes Bildschirmverfahren (GTAO oder SSAO mit Blur) in halber Auflösung umsetzen, Radius und Stärke einstellbar, Ergebnis temporal stabil (kein Flimmern bei Kamerabewegung).
3. AO nur auf Ambient und Sky-Ambient anwenden, nicht auf direktes Licht; Custom-Mesh3D-Shader erhalten den AO-Wert als Eingabe (`in.ambientOcclusion` o. ä.).
4. Optional Material-AO-Maps (glTF `occlusionTexture`) mitnehmen, falls noch nicht unterstützt.
5. Qualitätsstufen Off/Low/High, Standard Off für bestehende Projekte (pixelgleich); Kosten auf Desktop und dem Android-Referenzgerät messen.

**Abnahme:**

- [x] Das gegrabene Loch der Strandszene und Kontaktstellen von Objekten zeigen Verdeckung (Vorher/Nachher-Screenshot).
- [x] Mit AO Off bleibt die Ausgabe pixelgleich.
- [x] Gemessene GPU-Kosten je Stufe auf Desktop und Pixel 9a stehen in der Doku.

<a id="task-gfx-060"></a>

### GFX-060 – Shaderwerte je Renderer und UI-Bild ohne eigene Materialdatei setzen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze und Ausbau · **Belegstatus:** im Skill `funke-shader-targets` als Grenze genannt; Nutzungsbericht eines Agenten nach dem 3D-Rennspiel „Neon Drift“ (22.12.2026)

**Ausgangslage:** Shader-Properties gehören zum Material; je Objekt variiert nur `Color`. Für sieben Balken mit demselben UI-Shader waren deshalb sieben Materialdateien nötig. Weil Materialien geteilte Live-Assets sind, wirkt `SetFloat` auf alle Nutzer, und Scripts müssen Werte beim Beenden zurücksetzen. Dasselbe betrifft Trefferblitze, Auflösen-Effekte oder Ladezustände vieler gleicher Objekte.

**Dateien und Einstiegspunkte:**

- `Funke:Skills/funke/shaders/funke-shader-targets/SKILL.md` (heutige Grenze)
- `Funke:Funke-Engine/src/Graphics/CustomShader.cpp`, `CustomShaderLibrary.cpp`
- `Funke:Funke-Engine/src/Graphics/Instance44.hpp`, `Renderer3DMeshes.cpp` (3D-Instancing)
- `Funke:Funke-Engine/src/Gui/GuiRenderer.cpp` (UI-Bilder)

**Anweisungen:**

1. Einen kleinen Vertrag entwerfen: welche Property-Typen je Instanz erlaubt sind (zuerst `float`, Vektor, Farbe), wie viele, und wie der Shader sie kennzeichnet.
2. Für `MeshRenderer` und UI-`Image` umsetzen; weitere Renderer getrennt bewerten.
3. Instancing erhalten: Objekte mit gleichem Mesh und Material, aber unterschiedlichen Werten, sollen möglichst in einem Draw bleiben. Aufwand messen.
4. C#-API für Setzen, Lesen und Zurücksetzen; entscheiden und dokumentieren, ob Werte serialisiert und im Inspector gezeigt werden.
5. Shader ohne Kennzeichnung bleiben unverändert.

**Abnahme:**

- [ ] Zwei UI-Bilder mit demselben Material zeigen unterschiedliche `fill`-Werte.
- [ ] Viele gleiche Meshes mit unterschiedlichen Werten: Drawzahl und CPU-Zeit sind gemessen und dokumentiert.
- [ ] Das Materialasset bleibt nach dem Lauf unverändert, ohne Aufräumcode im Script.
- [ ] Doku, Shader-Skills und Beispiel sind aktualisiert.

<a id="task-gfx-061"></a>

### GFX-061 – Körnige und gezackte Screen-Space-Reflexionen in Nahansicht untersuchen und glätten

**Komplexität:** K3 · **Status:** offen · **Priorität:** P3 · **Art:** Prüfauftrag · **Belegstatus:** in Screenshots sichtbar, Ursache nur vermutet; Nutzungsbericht eines Agenten nach dem 3D-Rennspiel „Neon Drift“ (22.12.2026)

**Ausgangslage:** Mit `screenSpaceReflections: High` und Rauheit 0,16–0,20 zeigen Spiegelungen im Stand Körnung (Heckdiffusor eines Autos auf der Straße) und ausgefranste Kanten (Auto auf dem Garagenboden). Bei Fahrt fällt es kaum auf. Vermutete Ursache: Der Strahltest verwendet absichtlich ein festes Rauschmuster je Pixel gegen Streifenbildung. Ob eine Glättung folgt und wie viel die Dickenannahme beiträgt, wurde nicht geprüft. Folgeauftrag zu GFX-056.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3DScreenSpaceReflections.cpp` (`ssrTrace`, `jitter`, `thickness`)
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md` (Abschnitt Reflections)
- Beispielszenen: lokales Projekt `Funke/Projects/NeonDrift`, Szenen `Garage` und `Skyline`

**Anweisungen:**

1. Eine kleine Testszene mit stehender Kamera anlegen und die Beiträge trennen: Rauschen, Schrittzahl, Dickenannahme, fehlende Treffer.
2. Günstige Abhilfen vergleichen, etwa Trefferverfeinerung oder eine kanten- und rauheitsabhängige Glättung. Eine zeitliche Glättung nur, wenn Bewegung keine Schlieren zieht.
3. GPU-Zeit je Variante messen und Low und High getrennt festlegen.
4. Verbleibende Grenzen des Verfahrens dokumentieren.

**Abnahme:**

- [ ] Vorher-/Nachher-Bilder derselben Testszene zeigen weniger Körnung und ruhigere Kanten, auch bei bewegter Kamera.
- [ ] GPU-Kosten für Low und High sind dokumentiert.
- [ ] Mit `Off` bleibt das Bild unverändert.

<a id="task-gfx-064"></a>

### GFX-064 – Schattenkanten des Sonnenlichts mit dem Abstand zum Werfer weicher werden lassen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** im Code und in Screenshots belegt; Renderingvergleich mit einem Path-Tracing-Video in der Testszene „Courtyard“ (22.12.2026)

**Ausgangslage:** Die Schattenkaskaden werden mit einem PCF-Filter fester Breite gelesen. Der Schatten einer hohen Dachkante ist damit so scharf wie der eines Steins am Boden. Im Vergleichsvideo wird die Kante mit dem Abstand weicher. GFX-011 betrifft nur 2D-Schatten.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Shaders/Mesh.hpp` (PCF der Kaskaden)
- `Funke:Funke-Engine/src/Graphics/CustomShader.cpp` (gleiche Abtastung für eigene Shader, `sampleSunVisibility`)
- Directional Light: Serialisierung, Inspector, C#-API
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`
- Testszene: lokales Projekt `Funke/Projects/Courtyard` (`Tests/Input/views.json` rendert alle Blickpunkte, `cost.json` misst GPU-Pässe)

**Anweisungen:**

1. Blockersuche und variable Filterbreite (PCSS) als Qualitätsstufe umsetzen; die Weichheit als Winkelgröße der Sonne am Directional Light einstellbar machen.
2. Filterbreite je Kaskade in Weltmaß umrechnen, damit Kaskadengrenzen unsichtbar bleiben.
3. Rauschen, Bias und Peter-Panning bei breitem Filter prüfen, einschließlich Cutout-Materialien.
4. Punkt- und Spotlichter gesondert bewerten, nicht nebenbei umbauen.

**Abnahme:**

- [x] Ein Pfosten auf dem Boden zeigt am Fuß eine scharfe und mit wachsendem Abstand eine weichere Schattenkante.
- [x] Kein Flimmern in einer definierten Kamerafahrt und kein sichtbarer Sprung an Kaskadengrenzen.
- [x] Mit Standardwerten bleibt das Bild unverändert; GPU-Kosten sind dokumentiert.

**Ergebnis 22.12.2026:** `angularSize` am Directional Light (Standard 0 = bisheriger Filter) und Qualitätsstufe `softShadows`. GPU-Test: Kantenbreite wächst mit der Höhe des Werfers (0,05 m bei 1 m, 0,28 m bei 8 m, Sonne 5°), Off und 0° sind pixelgleich mit dem alten Filter, mit 1 und mehreren Kaskaden. Seitliche Kamerafahrt in Courtyard: Bildänderung zwischen Einzelbildern nicht größer als mit hartem Filter. Mesh-Pass 1440p, MSAA 4x, RX 7800 XT: 1,92 → 2,70 ms (Low) / 3,28 ms (High); auf Android nicht gemessen. Punkt- und Spotlichter bleiben beim festen Filter: ihre Kacheln sind nur ein Viertel so groß, der Nutzen ist kleiner als die Kosten je Licht.

<a id="task-gfx-065"></a>

### GFX-065 – Volumetrischen Nebel mit Sonnenstrahlen als eingebauten Effekt anbieten

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** als Projektshader umgesetzt und gemessen; Renderingvergleich mit einem Path-Tracing-Video in der Testszene „Courtyard“ (22.12.2026)

**Abhängigkeiten:** profitiert von [GFX-066](#task-gfx-066), ist aber ohne diese Aufgabe umsetzbar.

**Ausgangslage:** Die Engine kennt nur Entfernungsnebel. Lichtstrahlen in staubiger Luft entstanden in der Testszene über einen eigenen PostProcess-Shader: 56 Schritte je Pixel in voller Auflösung durch die Schattenkaskaden, dazu eine unverschattete Näherung für vier Leuchtquellen. Kosten: rund 2,4 ms bei 2560×1440 auf einer RX 7800 XT, etwa ein Drittel der gesamten GPU-Zeit. Transparente Flächen erhalten den Nebel der dahinterliegenden Tiefe.

**Dateien und Einstiegspunkte:**

- Vorlage: `Assets/Shaders/SunShafts.wgsl` und `Assets/Scripts/GlowFog.cs` der Testszene
- `Funke:Funke-Engine/src/Graphics/PostProcessing/`
- `Funke:Funke-Engine/src/Graphics/CustomShader.cpp` (`sampleSunVisibility`)
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`
- Testszene: lokales Projekt `Funke/Projects/Courtyard` (`Tests/Input/views.json` rendert alle Blickpunkte, `cost.json` misst GPU-Pässe)

**Anweisungen:**

1. Raymarch in reduzierter Auflösung mit tiefenbewusstem Hochskalieren gegen ein Froxel-Volume vergleichen.
2. Dichte, Höhenverlauf, Streurichtung und Farbe als Einstellungen anbieten; Punkt- und Spotlichter einbeziehen, verschattet soweit das Schattenbudget reicht.
3. Verhalten mit transparenten Flächen, Himmel, vorhandenem Entfernungsnebel und mehreren Kameras festlegen.

**Abnahme:**

- [x] Der Torbogenblick der Testszene (Blickpunkt 3) ist ohne eigenen Shader vergleichbar darstellbar, ohne Streifen oder Ränder an Tiefenkanten.
- [x] Die Kosten liegen bei gleicher Ansicht deutlich unter den 2,4 ms der Vorlage; die Messung ist dokumentiert.
- [x] Ausgeschaltet entstehen weder Kosten noch Bildänderungen.

**Ergebnis 22.12.2026:** Kameraeinstellung „Volumetric Fog“ mit Dichte, Farbe, Höhenverlauf, Streurichtung, Lichtstärke, Umgebungsanteil und Reichweite, dazu die Projektqualität `volumetricFog` (Off/Low/High). Raymarch in halber Auflösung, tiefenbewusst geglättet und hochskaliert; Punkt- und Spotlichter sind einbezogen und mit Schattenkarte auch verschattet. Gegen ein Froxel-Volume entschieden, ohne eines zu bauen: Transparente Flächen müssten es in ihrem Shader lesen, das Texturbudget der Mesh-Shader (16) ist aber ausgeschöpft; sie erhalten deshalb weiter den Nebel der dahinterliegenden Tiefe. RX 7800 XT, 2560 × 1440, MSAA 4x, Blickpunkt 3: 0,69 ms (High) und 0,53 ms (Low) statt 2,35 ms; Wald 1,08 ms statt 2,71 ms. Ausgeschaltet kein Pass und identisches Bild (GPU-Test). „Courtyard“ nutzt den eigenen Shader nicht mehr. Android ist nicht gemessen.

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

<a id="task-qal-014"></a>

### QAL-014 – Android-Export auf echtem arm64-Gerät end-to-end validieren

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Abhängigkeiten:** [QAL-023](#task-qal-023)

**Voraussetzungen:** Autorisiertes arm64-Ziel, Android-SDK/NDK und adb. Ein dediziertes Testpaket für die Installation verwenden.

**Ausgangslage:** Androidexport existiert, zielt derzeit auf arm64-v8a und wurde laut Dokumentation wenig auf Geräten getestet. Builder-Unit-Tests ersetzen externe Compiler und belegen allein keine startende APK.

**Stand 11.12.2026:** `scripts/dev/AndroidSmoke.ps1` (`scripts/ci/android_smoke_lane.py`) exportiert die versionierte Testszene `Tests/AndroidSmoke` mit `funke build --platform Android --development` als echte APK und prüft sie über `platform_export_smoke.py` auf dem explizit gewählten Gerät. Lauf auf Google Pixel 9a (`tegu`, Tensor G4, Mali-G715, Vulkan-Treiber 226504704, Android 17/API 37, Build `CP3A.261005.005`, ABI arm64-v8a); NDK 27.2.12479018, Build-Tools 36.0.0, android-36, JDK 21.0.8 (SDK/NDK aus Unity 6000.3.8f1), Commit `9cad085a` mit uncommitteten Änderungen im Arbeitsbaum. Der Positivfall bestand: Start, C#-Updates, PNG-Textur und WAV aus der APK geladen, stummer One-Shot spielt, Touch (Marker wechselt von Magenta auf Cyan, zweites Bildschirmfoto geprüft), Home und Rückkehr im selben Prozess (`OnApplicationPaused`, `OnFocusChanged`, 30 weitere Updates), Zurück-Taste → `Application.Quit` mit `OnApplicationQuit` und beendetem `main()`, Neustart lädt PlayerPrefs-Wert und Datei aus `PersistentDataPath` (`run=2 save=ok`), der beendete Prozess endete mit `EXIT_SELF`, kein Eintrag im Crash-Puffer. Die Negativfälle falscher Pixel, fehlender Marker und Script-Exception scheiterten wie verlangt. Nebenbefund (getrennter Fehler): Das Statistik-Overlay zeigt auf Android (ebenso Linux/macOS) Working Set und Private Commit als 0,0 MB, weil `StatsOverlay.cpp`/`DebugStats.cpp` sie nur unter Windows abfragten; am selben Tag behoben (`Platform::QueryProcessMemory`). **Offen:** dieselbe Prüfung mit einer APK, die `build_export_evidence.py --builder-request` aus einem sauberen Commit baut (nach QAL-023); erst dann gilt das erste Abnahmekriterium als erfüllt. Siehe [Platform export testing](Documentation/Editor/Platform-Export-Testing.md#local-android-device-run-on-11-december-2026-qal-014).

**Stand 11.12.2026 (abends, gebundener Lauf):** `AndroidSmoke.ps1 -BuildEvidence -SourceRoot <sauberer Checkout>` hat das ok-APK mit dem Produktions-Android-Builder in einem sauberen, abgetrennten Checkout von Commit `9cad085a5c28c85e87dc9470dabc24dced55d699` gebaut (`build_export_evidence.py --builder-request`, Quittung `passed`). Toolchain: NDK 27.2.12479018 (clang 18.0.3), CMake 4.4.0-rc3, Ninja 1.10.2, javac 21.0.8, D8 8.10.9, apksigner 0.9. Inventar-Hash `cd158bbe…`, 27,4 MB. Auf demselben Pixel 9a bestand `bound-pass` alle vorbereiteten Assertions: Start, Textur/Audio, Touch, Home/Rückkehr, Zurück → Quit mit `EXIT_SELF`, Neustart mit `run=2 save=ok`. Dabei standen `real_build`, `real_runtime` und `physical_device` auf passed; in sechs Wiederholungen ebenso. Quittungen für ein fremdes APK, einen anderen Commit, ein anderes Ziel, einen beliebigen Build-Befehl oder einen Mock scheiterten vor der Installation. `wrong-pixel`, `missing-marker` und `script-exception` scheiterten wie verlangt. **Neuer, getrennter Befund (offen, nicht behoben):** Der ungebundene `pass`-Lauf mit demselben APK blieb einmal nach `Application.Quit` in `AAudioStream_close` beim Herunterfahren hängen; `Finished main function` erschien nie, und der Lauf scheiterte wie vorgesehen. Das war 1 von 8 Zurück-→-Quit-Abläufen dieses APKs; in sechs Wiederholungen mit Stack-Watcher (`debuggerd -b`) trat es nicht wieder auf, daher fehlen Native-Stacks. Er gehört als eigener Bug zur Audio-Abschaltung auf Android (miniaudio/AAudio), nicht zu QAL-014. Belege: `bin-int\_agent\q23\android-bound\` (`summary.json`, `build-proof\`, `runs\pass\game.log`), `bin-int\_agent\q23\android-repeat\`, `bin-int\_agent\q23\android-repeat-2\`. Siehe [Platform export testing](Documentation/Editor/Platform-Export-Testing.md#bound-export-runs-on-11-december-2026-qal-023).

**Dateien und Einstiegspunkte:**

- `Funke:platforms/Funke.Platform.Android/Builder/build.py`
- `Funke:platforms/Funke.Platform.Android/Native/AndroidMain.cpp`
- `Funke:platforms/Funke.Platform.Android/Java/dev/funke/player/FunkeActivity.java`
- `Funke:scripts/ci/platform_export_smoke.py`
- `Funke:Github-Docs/Documentation/Editor/Platform-Export-Testing.md`

**Anweisungen:**

1. Baue eine kleine versionierte Testszene mit vorher festgelegten Bildmerkmalen und unabhängigen Script-/Asset-/Save-Markern als echte APK.
2. Installiere auf einem explizit ausgewählten Testgerät und erfasse Androidversion, GPU/Treiber, ABI, Exporthash und SDK/NDK-Versionen.
3. Prüfe Start, C#-Updates, Touch, Assetload, Audioinitialisierung, Save-/Load, Hintergrund/Vordergrund und sauberes Beenden.
4. Führe den vorhandenen Smoke-Harness mit Log- und Pixelassertions aus und ergänze fehlende Prüfungen ohne Erfolgsmarker zu simulieren.
5. Bewahre Logs, Bild und Ergebnisreport auf; führe tatsächlich gefundene Fehler getrennt als belegte Bugs.

**Abnahme:**

- [x] Eine aus dem geprüften Commit gebaute APK läuft auf dem angegebenen Gerät und erfüllt alle vorbereiteten Assertions. (11.12.2026: `bound-pass` auf Pixel 9a `55021JEBF04033`, Commit `9cad085a`, 7 von 7 vollständigen gebundenen Läufen bestanden; `bin-int\_agent\q23\android-bound\summary.json`)
- [x] Scriptabsturz, fehlender Marker oder falsches Bild führt zum Fehler.
- [x] Ohne verfügbares Gerät lautet der Status blockiert/unverifiziert, nicht bestanden.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Editor/Platform-Export-Testing.md) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/scripts/ci/platform_export_smoke.py) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/platforms/Funke.Platform.Android/Builder/build.py)

<a id="task-qal-016"></a>

### QAL-016 – iOS-Export auf einem physischen Gerät beweisen

**Komplexität:** K3 · **Status:** offen · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [QAL-023](#task-qal-023)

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

**Abhängigkeiten:** [QAL-023](#task-qal-023)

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

**Abhängigkeiten:** [QAL-023](#task-qal-023)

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

<a id="task-qal-023"></a>

### QAL-023 – Exportbelege bis zum tatsächlich ausgeführten Zielartefakt prüfen

**Komplexität:** K3 · **Status:** erledigt (lokal auf echten Zielen belegt; der CI-Job `web-export-smoke` bestand am 16.12.2026) · **Priorität:** P1 · **Art:** Prüfauftrag · **Belegstatus:** belegt

**Stand 11.12.2026:** Der Produktionsbuilder lief über `build_export_evidence.py --builder-request` in einem sauberen, abgetrennten Checkout von Commit `9cad085a5c28c85e87dc9470dabc24dced55d699` (Worktree mit Submodulen aus dem lokalen Checkout, nur die gepinnten Vendor-Patches; neu: `scripts/dev/CleanCheckout.ps1` richtet ihn ein und prüft die Quellidentität). Beide Lanes haben dafür `--build-evidence`: `android_smoke_lane.py` neu, `web_smoke_lane.py` um `mock-receipt` und einen eigenen Plattform-Cache für fremde Checkouts ergänzt. Die Quittungen nennen Commit, Builder-Skript und SHA-256, Request-Hash, Ziel (Plattform, Development, Module, Skriptsprachen, App-Name), Toolchain mit Versionen (Android: NDK-clang 18.0.3 aus NDK r27c, CMake 4.4.0-rc3, Ninja 1.10.2, javac 21.0.8, D8 8.10.9, apksigner 0.9, Python 3.13.7; Web: .NET 11.0.100-rc.1, emcc 6.0.3 des wasm-tools-Workloads, CMake, Ninja, Python) und den Inventar-Hash des Exports. `platform_export_smoke.py --build-evidence --expected-commit --require-builder-request` hat diese Bindung auf echten Zielen abgenommen: **Android** auf dem Pixel 9a (`55021JEBF04033`), APK-Hash `cd158bbe…`: `bound-pass` bestand mit allen Schritten (`real_build`, `real_runtime` und `physical_device` = passed), sechs Wiederholungen ebenso (ein ungebundener Lauf desselben APKs hing einmal beim Beenden in `AAudioStream_close`, getrennter Befund unter QAL-014). **Web** in Chrome 158, Export-Hash `63f9be53…`: `bound-pass` bestand auf SwiftShader (`hardwareCompatibilityEvidence: false`) und getrennt auf dem AMD-Hardwareadapter (`hardwareCompatibilityEvidence: true`). Auf beiden Zielen scheiterten vor dem Start (nichts installiert, kein Browser geöffnet) die Quittung des ok-Exports an einem fremden Export (`foreign-artifact`), ein anderer Commit (`wrong-commit`), ein anderes Ziel (`wrong-target`), die Quittung eines beliebigen Build-Befehls (`command-receipt`) und eine als `unit_mock` markierte Quittung (`mock-receipt`). Neuer Test `scripts/ci/test_smoke_lanes.py` prüft die Verdrahtung dieser Fälle in beiden Lanes. Nebenbefund, behoben: Ein zweiter Checkout mit eigenem .NET-WebAssembly-SDK leerte den gemeinsamen Emscripten-Cache (Emscripten prüft den Compilerpfad), und der Seed-Marker verhinderte danach das erneute Befüllen; der Cache ist jetzt pro SDK-Pfad getrennt (`dotnet_wasm.py`). Belege: `bin-int\_agent\q23\android-bound\` (`summary.json`, `build-proof\`, `runs\`), `bin-int\_agent\q23\android-repeat\`, `bin-int\_agent\q23\android-repeat-2\`, `bin-int\_agent\q23\web-software-2\` (`build-proof\`, `summary-runs-software*.json`, `summary-runs-hardware.json`). Siehe [Platform export testing](Documentation/Editor/Platform-Export-Testing.md#bound-export-runs-on-11-december-2026-qal-023).

**Verbleibende Arbeit und Abnahme:**

- [x] Produktionsbuilder mit `--builder-request` in einem sauberen Job ausführen. Commit, Toolchain, Ziel und Hash des Exports mit dem Runtime-Bericht verbinden. Auf echten Zielen abnehmen und belegen, dass ein Mock oder ein fremdes Artefakt die Prüfung nicht erfüllt. (11.12.2026, lokal in einem sauberen Checkout auf Pixel 9a und in Chrome; der CI-Job baut im eigenen sauberen Checkout, sein erster Lauf ist unter QAL-018 offen.)

**Dateien und Einstiegspunkte:**

- `Funke:scripts/ci/test_android_builder.py`
- `Funke:scripts/ci/test_ios_builder.py`
- `Funke:scripts/ci/test_web_builder.py`
- `Funke:scripts/ci/platform_export_smoke.py`
- `Funke:.github/workflows/platform-smoke.yml`
- `Funke:Github-Docs/Documentation/Editor/Platform-Export-Testing.md`

<a id="task-qal-027"></a>

### QAL-027 – Gesperrte Git- und lokale Pakete reproduzierbar wiederherstellen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Ergebnis 14.12.2026:** Im Windows-Editor zeigten die Sandboxprojekte den gesperrten Commit und den Handlungstext zum fehlenden lokalen Ordner. Git stellte 1.0.0 trotz Branchstand 1.1.0 wieder her. Ein geänderter lokaler Inhalt brach die gesamte Transaktion ab. Der Editor bewahrt die Sperrdatei auch nach dem Paketbuild. [Paketsystem](Documentation/Packages/Package-System.md)

- [x] Restore-Banner des Package Managers in einem Sandboxprojekt sichtbar prüfen (Lock mit Git-Eintrag aus lokalem Bare-Repository und fehlendem lokalem Ordner): fehlende Einträge zeigen ihren Handlungstext, Restore installiert den Git-Commit und rollt bei geändertem lokalem Ordner alles zurück.

**Voraussetzungen:** Gitrestore benötigt erlaubten Zugang zum referenzierten Repository; lokale Pfade müssen bewusst vom Nutzer verfügbar gemacht werden. Private Credentials nicht ins Lockfile schreiben. Netzwerkdownloads zusätzlich.

**Ausgangslage:** Known Limitations erklärt: Restore locked versions rekonstruiert Registryreleases anhand URL/SHA-256, Git- und lokale Pakete müssen derzeit manuell neu installiert beziehungsweise kopiert werden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Packages/PackageLock.cpp`
- `Funke:Funke-Engine/src/Packages/PackageLock.hpp`
- `Funke:Funke-Engine/src/Packages/PackageManager.cpp`
- `Funke:Funke-Editor/src/Gui/PackageManagerPanel.cpp`
- `Funke:Github-Docs/Documentation/Packages/Package-System.md`

**Anweisungen:**

1. Prüfe Lockfileschema und Source-Type-Modell; erhalte bestehende Registryrestore-Semantik.
2. Speichere für Gitquellen einen unveränderlichen Commit sowie die überprüfte Quelle statt nur eines beweglichen Branchnamens.
3. Definiere für lokale Pakete einen expliziten Pfad-/Snapshot-/Hashvertrag; fehlende lokale Inhalte müssen klar benannt werden und dürfen nicht still durch andere Quellen ersetzt werden.
4. Implementiere Restore mit Zwischenverzeichnis, Versionsprüfung und konsistenter Fehlerbehandlung ohne bereits gültige Installationen zu zerstören.
5. Teste frischen Checkout, nicht mehr vorhandenen Commit, geänderte lokale Inhalte, Offlinefall und erfolgreiche reproduzierbare Wiederherstellung.

**Abnahme:**

- [x] Ein Git-Lockfile stellt denselben Commit wieder her und driftet nicht auf einen neueren Branchstand.
- [x] Lokale Pakete sind entweder reproduzierbar verfügbar oder mit konkreter Handlungsanweisung als fehlend markiert.
- [x] Fehlgeschlagener Restore lässt keine halb aktualisierte Paketmenge als erfolgreich installiert erscheinen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Packages/PackageLock.cpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Packages/Package-System.md)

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

<a id="task-qal-032"></a>

### QAL-032 – Paketzustände geladen, initialisiert und fehlgeschlagen trennen und im Update-Rollback prüfen

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P1 · **Art:** Fehler · **Belegstatus:** durch Test belegt

**Stand 16.12.2026:** Entscheidung: „initialisiert“ ist der einzige Zustand, der als geladen zählt. Ein Rückgabewert ungleich 0 aus `FunkePackage_OnLoad` (DLL und statisch gelinkt) führt jetzt zu `FunkePackage_OnUnload`, `SceneManager::UnregisterOwner`, Entladen der Bibliothek und einem Eintrag in `PackageHost::GetLoadFailures()` (Name, Version, Grund); auch Abstürze in `OnLoad` und vom OS-Loader abgelehnte Bibliotheken werden dort geführt. DLL-Einträge bestimmt jeder Ladedurchlauf neu, gelinkte bleiben bis zum nächsten erfolgreichen Laden. `IsPackageLoaded` bleibt dadurch falsch, die vorhandene Prüfung `ShouldRollbackAfterLoad` rollt zurück; die Meldung nennt „failed to initialize“ mit dem Rückgabewert. Package Manager: Zeile zeigt „Not loaded: …“, `package.status` liefert `loadFailure`/`loadFailures`. Nachweis: Engine-Test `A package whose FunkePackage_OnLoad returns non-zero is not loaded and records why`; Rollback-Harness mit neuem Szenario `native-init-failure`, Lauf `run-20261216-145515`: 9/9 wiederhergestellt, gültiges Update bestanden. Suites: Engine 1248/1248, Editor 379/379, C# 846/846. Nicht ausgeführt: das neue Szenario gegen den alten `PackageHost` (dieselbe Datei trägt fremde uncommittete Änderungen); Linux/macOS (siehe QAL-028). [Bericht](Documentation/Packages/Update-Rollback-Verification-2026-12.md)

**Ausgangslage:** `FunkePackage_OnLoad` darf einen Wert ungleich null zurückgeben. `PackageHost` protokolliert das, behält das Modul und trägt das Paket als geladen ein (dokumentierte Entscheidung). `FunkePackageInstaller::ShouldRollbackAfterLoad` prüft nur `IsPackageLoaded`; ein Update mit fehlgeschlagener Initialisierung wird deshalb bestätigt statt zurückgerollt.

**Abhängigkeiten:** berührt QAL-028 (Rollback-Abnahme).

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Core/PackageHost.cpp`
- `Funke:Funke-EditorCore/src/Editor/FunkePackageInstaller.cpp` (`ShouldRollbackAfterLoad`)
- `Funke:Funke-Editor/src/Gui/PackageManagerPanel.cpp`
- `Funke:scripts/ci/package_update_rollback_test.py`
- `Funke:Tests/Fixtures/TransactionReferencePackage`

**Anweisungen:**

1. Führe im `PackageHost` getrennte Zustände für geladen, initialisiert und fehlgeschlagen und eine Abfrage dafür.
2. Lass den Updateabschluss den initialisierten Zustand verlangen; ein Nonzero-Return löst den Rollback aus.
3. Zeige ein fehlgeschlagenes Paket im Paketmanager als solches an.
4. Ergänze den Rollback-Harness um den Fall „OnLoad gibt Fehler zurück".

**Abnahme:**

- [x] Ein Update auf eine Version mit fehlschlagendem `OnLoad` stellt die vorige Version wieder her.
- [x] Die bestehenden 8 Fehlerfälle bestehen weiter.

<a id="task-wld-003"></a>

### WLD-003 – Einfaches geometrisches LOD mit Hysterese und Debuganzeige anbieten

**Komplexität:** K3 · **Status:** erledigt · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** belegt

**Ergebnis 14.12.2026:** Zwei explizite Geometriestufen mit Hysterese je Kamera, eigenen Bounds und Debugfarben. Bei 128 Instanzen sank die Dreieckszahl von 131.072 auf 1.536 bei jeweils einem Draw. Kamerasprung und Wechselkosten sind geprüft. [Messung](Documentation/Engine-Core/Navigation-and-Worlds.md#geometric-lod-measurement)

**Abhängigkeiten:** WLD-001 (erledigt; siehe Vertragsdokumentation), [PRF-002](#task-prf-002)

**Voraussetzungen:** Neue Engine-/Paketfunktionen benötigen zusätzlich passende native Builds und praktische Szenenprüfung.

**Ausgangslage:** Die Engine bietet Culling und Animation-Distance-Rate. Daraus folgt noch keine allgemeine geometrische LOD-Pipeline für große Welten.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Engine/src/Components/Graphics/MeshRendererComponent.hpp`
- `Funke:Funke-Editor/src/Gui/ (LOD-Inspector neu)`

**Anweisungen:**

1. Prüfe vorhandene spielspezifische LODs und definiere zunächst explizite Meshstufen statt automatische Vereinfachung als Nebenaufgabe.
2. Wähle Stufen nach nachvollziehbarer Bildschirmgröße/Distanz mit Hysterese; definiere Schatten- und Materialverhalten.
3. Ergänze Serialisierung, Inspector, Boundsvalidierung und Debugfarben für aktive Stufen.
4. Prüfe Instancing-Gruppen, Kamerawechsel und schnelle Bewegungen; miss Drawcalls, Dreiecke und Wechselkosten.

**Abnahme:**

- [x] LOD-Wechsel flackern nicht an einer festen Grenze.
- [x] Bounds/Culling passen zu allen Stufen.
- [x] Die Szene zeigt einen messbaren Nutzen unter dokumentierter Last.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Renderer3D.cpp)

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

<a id="task-edt-033"></a>

### EDT-033 – Graphemcluster, kombinierende Zeichen und Caret-Bewegung korrekt behandeln

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Caret, Backspace/Delete, Klicks, Auswahl und Zeichenumbruch arbeiten auf erweiterten Graphemclustern nach UAX #29 (Unicode 17.0, alle 766 offiziellen Testfälle); gespeicherter Text bleibt unverändert. [Text shaping](Documentation/Assets/Text-Shaping.md)

**Abhängigkeiten:** EDT-031 und EDT-032 (erledigt; siehe [Text shaping](Documentation/Assets/Text-Shaping.md))

**Ausgangslage:** Kombinierende Zeichen werden laut Dokumentation nicht korrekt positioniert; der bestehende Textfeldcode arbeitet mit UTF-8-Bytepositionen und Codepoints. Darstellung und Editiergrenzen müssen gemeinsam weiterentwickelt werden. Für internationale Veröffentlichungen priorisieren; ein bewusst deutsch/englisch begrenztes Spiel kann diesen Ausbau zurückstellen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Systems/UIEventSystem.cpp`
- `Funke:Funke-Engine/src/Graphics/Text/TextRenderer.cpp`
- `Funke:Funke-ScriptCore/Source/Funke/Utility/TextUtility.cs`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`

**Anweisungen:**

1. Definiere anhand Unicode-Graphemgrenzen, was ein editierbarer sichtbarer Cluster ist; trenne Byteoffsets, Codepoints, Grapheme und Shapingcluster.
2. Nutze Shaping-Offets für kombinierende Zeichen statt manuellem Sonderfallzeichnen.
3. Passe links/rechts, Backspace/Delete, Auswahl, Maus-Hit-Test und Zeilenwechsel an die Cluster-/Bidi-Mappings an.
4. Prüfe vor- und nachkomponierte Akzente, mehrere kombinierende Zeichen, Surrogat-/Nicht-BMP-Eingaben und Emoji-ZWJ-Sequenzen auch dann, wenn Farbdarstellung noch fehlt.

**Abnahme:**

- [x] Caret und Löschen zerlegen keine sichtbaren Graphemcluster unabsichtlich.
- [x] Akzentposition und gemessene Breite stimmen mit dem Shapingrun überein; gespeicherter Unicode-Text bleibt unverfälscht.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Systems/UIEventSystem.cpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Text/TextRenderer.cpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-ScriptCore/Source/Funke/Utility/TextUtility.cs) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md)

<a id="task-edt-034"></a>

### EDT-034 – Optionales Rendering von Color-Font-/Emoji-Glyphen ergänzen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [EDT-030](#task-edt-030), EDT-031 (erledigt; siehe [Text shaping](Documentation/Assets/Text-Shaping.md)), [EDT-033](#task-edt-033)

**Ausgangslage:** Farbemoji-Rendering fehlt. Das ist für viele Spiele optional und soll nach den grundlegenden Font-/Shaping-/Eingabefähigkeiten priorisiert werden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Text/Font.cpp`
- `Funke:Funke-Engine/src/Graphics/Text/FontManager.cpp`
- `Funke:Funke-Engine/src/Graphics/Text/TextRenderer.cpp`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`

**Anweisungen:**

1. Wähle explizit unterstützte Color-Fontformate anhand einer verfügbaren Font-/Rasterizerbibliothek und dokumentiere nicht unterstützte Formate.
2. Erweitere Atlas, Material-/Blendpfad und Glyphenmetadaten für farbige Raster ohne Regression bei monochromen Texten.
3. Verbinde Variation-Selector-/ZWJ-Ergebnisse mit den vorhandenen geformten Runs und Fallbackfonts.
4. Prüfe Skalierung, gemischte Text-/Emoji-Zeilen, fehlende Glyphen und Speichergrenzen großer Color-Atlanten.

**Abnahme:**

- [ ] Mindestens das ausdrücklich gewählte Color-Fontformat rendert korrekt.
- [ ] Monochrome Fonts bleiben unverändert; Format-, Plattform- und Fontlizenzgrenzen sind dokumentiert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Text/Font.cpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Text/FontManager.cpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Text/TextRenderer.cpp) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md)

<a id="task-edt-035"></a>

### EDT-035 – Restoration-Vertrag für Paketkomponenten in Editor-Transaktionen einführen

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P1 · **Art:** Dokumentierte Grenze · **Belegstatus:** bestätigt

**Voraussetzungen:** Ein Referenzpaket für den Enginevertrag.

**Ausgangslage:** EditorSceneEdit lehnt Komponenten mit ownerId und betroffene Teilbäume mit Paketkomponenten ab, weil deren Wiederherstellung nicht garantiert ist. Diese Grenze darf nicht bloß entfernt werden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Bridge/EditorSceneEdit.cpp`
- `Funke:Funke-Engine/src/Scene/ComponentInfo.hpp`
- `Funke:Funke-Engine/src/Packages/PackageRegistration.hpp`
- `Funke:Funke-EditorCore/src/Undo/StructureEditCommand.cpp`
- `Funke:Tests/Funke-Editor-Tests/src/EditorSceneEditTests.cpp`

**Anweisungen:**

1. Definiere eine opt-in Fähigkeit für Snapshot, Validierung, Restore und Ressourcen-/Lifecycle-Behandlung von Paketkomponenten.
2. Prüfe vor einer Batchmutation, ob sämtliche betroffenen Komponenten den benötigten Vertrag erfüllen; lasse unsichere Pakete weiterhin nachvollziehbar ablehnen.
3. Implementiere den Vertrag zunächst für eine konkrete offizielle Paketkomponente gemeinsam mit deren Paketcode.
4. Integriere Undo/Redo und Fehler-Rollback und prüfe Version-Mismatch, Paket entladen, Restore wirft und externe Ressourcen.

**Abnahme:**

- [x] Die ausgewählte Paketkomponente kann per apply, Undo und Redo vollständig und identitätserhaltend verändert werden.
- [x] Nicht optierte Komponenten bleiben sicher abgewiesen; ein Restorefehler wird als eigener Status mit Recoveryinformation ausgegeben.

**Stand 11.12.2026:** `ComponentRestoreContract` an `ComponentInfo` (Version, `Validate`, `OnRestored`), gesetzt mit `Package::SetRestoreContract<T>`. Paketkomponenten ohne Vertrag werden vor jeder Mutation mit `unsupported_operation` abgewiesen, auch in betroffenen Teilbäumen. Undo nach Paket-Unload meldet `package_unloaded`, ein Restorefehler `restore_failed` mit `recoveryRequired` und `history.recover`. Fixture `Tests/Fixtures/TransactionReferencePackage`, Editor-Tests bestanden. Doku: Editor-Bridge.md, Package-System.md.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Editor/src/Bridge/EditorSceneEdit.cpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Scene/ComponentInfo.hpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Packages/PackageRegistration.hpp) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Editor/src/Undo/StructureEditCommand.cpp) · [Beleg 5](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Tests/Funke-Editor-Tests/src/EditorSceneEditTests.cpp)

<a id="task-edt-036"></a>

### EDT-036 – Dynamische Managed-Komponenten in Transaktionen kontrolliert unterstützen

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P1 · **Art:** Dokumentierte Grenze · **Belegstatus:** bestätigt

**Abhängigkeiten:** [EDT-012](#task-edt-012), [EDT-035](#task-edt-035)

**Ausgangslage:** EditorSceneEdit lehnt isDynamic-Komponenten derzeit ab. Scripting-Daten und dynamischer Storage existieren bereits; die Lücke ist ihre sichere transaktionale Wiederherstellung.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Bridge/EditorSceneEdit.cpp`
- `Funke:Funke-Engine/src/Scene/DynamicComponentStorage.hpp`
- `Funke:Funke-ScriptCore/Source/Funke/Interop/DynamicComponentRegistrar.cs`
- `Funke:Tests/Funke-ScriptCore-Tests/ManagedComponentStoreTests.cs`
- `Funke:Tests/Funke-Editor-Tests/src/EditorSceneEditTests.cpp`

**Anweisungen:**

1. Erfasse unterstützte dynamische Feldtypen, Identitäten, Registrierungsrevisionen und Abhängigkeiten zum geladenen Scriptkontext.
2. Implementiere Snapshot-/Restore-Adapter über den gemeinsamen Restoration-Vertrag und verweigere nicht serialisierbare Zustände gezielt.
3. Fixiere eine Transaktion auf dieselbe Script-/Schemaversion oder breche vor Mutation ab, wenn währenddessen Hot Reload beginnt.
4. Prüfe Apply/Undo/Redo über Entfernen/Readd, Typänderung und fehlgeschlagene Registrierung hinweg.

**Abnahme:**

- [x] Unterstützte dynamische Komponenten lassen sich verlässlich transaktional bearbeiten.
- [x] Ein Schemawechsel während der Operation erzeugt einen klaren Konflikt statt Restore in einen falschen Speicherlayoutstand.

**Stand 11.12.2026:** C#-`IComponent`-Structs erhalten aus der verwalteten `layout:`-Beschreibung einen Restore-Vertrag (`DynamicRestoreContract`), dessen Version ein Fingerabdruck des Byte-Layouts ist; unbekannte Layouts und zeigergroße Handle-Felder bleiben abgewiesen. Ein Hot Reload mit geändertem Layout lässt ältere Undo-Schritte mit `schema_conflict` scheitern statt in das falsche Layout zu schreiben. Editor-Tests (`DynamicComponentTransactionTests.cpp`), xUnit `ComponentRestoreLayoutTests` und der echte Assembly-Wechsel (Feldtausch gleicher Größe ändert die Version) bestanden.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Editor/src/Bridge/EditorSceneEdit.cpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Scene/DynamicComponentStorage.hpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-ScriptCore/Source/Funke/Interop/DynamicComponentRegistrar.cs) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Tests/Funke-ScriptCore-Tests/ManagedComponentStoreTests.cs) · [Beleg 5](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Tests/Funke-Editor-Tests/src/EditorSceneEditTests.cpp)

<a id="task-edt-037"></a>

### EDT-037 – Native-Script-Teilbäume für sichere Edit-Batches freischalten

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P1 · **Art:** Dokumentierte Grenze · **Belegstatus:** bestätigt

**Abhängigkeiten:** EDT-011 (erledigt; siehe [Vertragsdokumentation](Documentation/Editor/Verified-Contracts-2026-11.md)), [EDT-035](#task-edt-035)

**Ausgangslage:** Betroffene Teilbäume mit ScriptType::Native werden ausdrücklich abgewiesen. Inspectorfelder existieren, garantieren aber allein noch keine vollständige Wiederherstellung von nativen Callback-/Ressourcenzuständen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-EditorCore/src/Bridge/EditorSceneEdit.cpp`
- `Funke:Funke-Engine/src/Scripting/NativeScriptHost.cpp`
- `Funke:Funke-Engine/src/Scripting/NativeScriptField.hpp`
- `Funke:Funke-Engine/src/Scripting/ScriptSystem.cpp`
- `Funke:Tests/Funke-Editor-Tests/src/EditorSceneEditTests.cpp`

**Anweisungen:**

1. Definiere zunächst einen Editmode-Vertrag für authored native Felder, Scriptzuordnung und Referenzen; behandle beliebigen Laufzeitspeicher nicht als serialisierbar.
2. Verhindere oder versioniere Native-DLL-Reload während eines laufenden Apply/Undo-Restore.
3. Nutze die gemeinsamen Restoration-Fähigkeiten, sodass native Skripte ohne vollständigen Vertrag weiterhin abgewiesen werden.
4. Prüfe Entity-Löschen, Wiederherstellen, Native-Konstruktor-/Destruktorfehler, ABI-Wechsel und Undo nach neuem DLL-Build.

**Abnahme:**

- [x] Ein klar definierter nativer Skripttyp ist in Edit-Batches mit stabiler Identität und authored Feldern unterstützt.
- [x] Kein Batch lädt alte Funktionspointer nach DLL-Unload wieder; nicht rekonstruierbarer nativer Zustand bleibt ausdrücklich nicht unterstützt.

**Stand 11.12.2026:** Edit-Mode-Vertrag: Batches setzen Klasse und authored Felder (Text in `ScriptComponent::PendingFieldValues`, wie die Szene sie speichert); Undo/Redo stellt Skripteintrag und Werte wieder her, nie Instanzspeicher oder Funktionszeiger. Entities mit lebender nativer Instanz (Play) bleiben abgewiesen; `NativeScriptHost::IsLiveInstance` erkennt veraltete Zeiger nach einem Unload. `NativeScriptHost::GetLoadGeneration` macht Laden/Entladen der DLL zwischen Validierung und Commit zum `revision_conflict`. Tests: `NativeScriptTransactionTests.cpp` (ohne DLL lokal bestanden; der DLL-Fall läuft in `scripts/ci/native_scripting_test.py` und hat lokal mit der echten Convenience-DLL bestanden). Native Konstruktor-/Destruktorfehler betreffen nur Play-Instanzen, die Batches nicht anfassen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Editor/src/Bridge/EditorSceneEdit.cpp) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Scripting/NativeScriptHost.cpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Scripting/NativeScriptField.hpp) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Scripting/ScriptSystem.cpp) · [Beleg 5](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Tests/Funke-Editor-Tests/src/EditorSceneEditTests.cpp)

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

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [GFX-017 (erledigt)](Documentation/Engine-Core/3D-Asset-Workflow-Verification.md)

**Voraussetzungen:** Lizenzierte Importbibliothek, Plattformbuilds und GPU-/Importfixtures.

**Ausgangslage:** FBX wird nicht unterstützt. Das ist eine Importlücke, keine Aussage über bereits vorhandene OBJ-/glTF-Funktionalität.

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

- [ ] Der definierte FBX-Minimalumfang funktioniert auf der vorgesehenen Desktopmatrix.
- [ ] Material-/Transformzuordnung stimmt für die Referenzdateien.
- [ ] Nicht implementierte Animation-/Formatvarianten werden nicht als unterstützt beworben.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L265-L269) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/MeshAsset.cpp)

<a id="task-gfx-019"></a>

### GFX-019 – Transparenzgrenzen reproduzieren und einen begrenzten verbesserten Renderpfad anbieten

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Transparenzgrenzen sind in einer Referenzszene reproduziert; Materialien können Weighted Blended, Sorted Back Faces First und Transparent Shadows (Opaque/None/Dithered) wählen. Die Standardausgabe ist pixelgleich. [Prüfbericht](Documentation/Engine-Core/3D-Transparency-Verification.md)

**Abhängigkeiten:** [GFX-016 (erledigt)](Documentation/Engine-Core/3D-Asset-Workflow-Verification.md)

**Ausgangslage:** Transparente Meshes werden nach Objektzentrum sortiert, nur Frontfaces gezeichnet und bei Cast Shadows opak verschattet. Sich schneidende/konkave transparente Objekte sind dadurch ausdrücklich eingeschränkt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Engine/src/Graphics/Material.hpp`
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`

**Anweisungen:**

1. Erstelle Referenzszenen für zwei sich schneidende Flächen, ein konkaves Mesh, Rückseiten und Glasschatten.
2. Lege je Fall einen expliziten Vertrag fest: Double-Sided-Option, Shadow-Modus und ein opt-in verbessertes Transparenzverfahren.
3. Implementiere einen begrenzten Pfad wie Depth-Peeling mit festen Layern oder dokumentierte Order-Independent-Approximation; behaupte keine universell korrekte Sortierung.
4. Erhalte den bisherigen günstigen Alpha-Sortierpfad als Default für einfache Szenen.
5. Vergleiche Bildfehler, GPU-Zeit und Speicherverbrauch anhand der Referenzszenen.

**Abnahme:**

- [x] Unterstützte Problemfälle verbessern sich reproduzierbar und bleiben bei Kamerabewegung stabil.
- [x] Rückseiten- und Schattenverhalten sind explizit einstellbar statt zufällig.
- [x] Unvermeidbare Grenzen des gewählten Verfahrens sind dokumentiert.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L55-L57) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Renderer3D.cpp#L2551)

<a id="task-gfx-020"></a>

### GFX-020 – Punkt- und Spotlichtschatten mit begrenztem Schattenbudget implementieren

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Ergebnis 13.12.2026:** Punkt- und Spotlichter werfen optional Schatten mit einem Budget von 8 Kacheln pro Ansicht; Überschreitungen erzeugen eine Warnung. GPU-Test, Bildbelege und Kosten liegen vor. [3D](Documentation/Engine-Core/3D.md)

**Abhängigkeiten:** [GFX-016 (erledigt)](Documentation/Engine-Core/3D-Asset-Workflow-Verification.md)

**Ausgangslage:** Aktuell wirft ausschließlich das Haupt-Directional-Light Schatten. Point-/Spot-Lights sind vorhanden, werfen aber keine Schatten.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Engine/src/Graphics/Lighting3D.hpp`
- `Funke:Funke-Engine/src/Graphics/Shader.cpp`

**Anweisungen:**

1. Definiere ein Schattenbudget und Auflösungsstufen für lokale Lichter; starte mit einem Spot und einem Punktlicht.
2. Implementiere Spot-Shadowmaps und einen geeigneten Punktlichtpfad einschließlich Culling und stabiler Ressourcenverwaltung.
3. Ergänze Bias, Reichweite, Quality-Fallback und pro-Licht-Einstellungen.
4. Binde opaque/cutout/skinned/custom-displaced Casters konsistent ein.
5. Prüfe bewegte Lichtquellen, Schattenatlas-Recycling und Budgetüberschreitungen.

**Abnahme:**

- [x] Ein Punkt- und ein Spotlicht werfen in Referenzszenen korrekte Schatten.
- [x] Keine ungültige Ressourcennutzung beim Ein-/Ausschalten oder Wiederverwenden von Lichtern.
- [x] Leistungs- und Speichermehrkosten sind für den definierten Budgetfall gemessen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L127-L134) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L269)

<a id="task-gfx-022"></a>

### GFX-022 – Environment-Cubemap-Reflexionen mit vorgefilterten Roughness-Stufen ergänzen

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** durch Test belegt

**Ergebnis 18.12.2026:** [Environment Lighting](Documentation/Engine-Core/3D.md#environment-lighting) an der Camera 3D (Standard aus): Ambient- und Spiegellicht kommen aus einer Environment Map (äquirektanguläres Panorama, `.hdr` linear HDR, sonst sRGB) oder ohne Map aus dem in eine Cubemap erfassten Himmel der Kamera, auch aus eigenen Skybox-Shadern. Compute-Shader filtern per GGX-Importance-Sampling in sechs Roughness-Stufen (128 bis 4 Texel) und eine 32-Texel-Irradiance-Cubemap; die BRDF ist der vorhandene analytische Split-Sum-Fit. Neuerfassung nur bei geänderten Eingaben (Himmelsfarben, Material, Shader, Eigenschaften, Texturen, Sonne, Map) bzw. per Refresh-Intervall. Standard-PBR und `fnk_shade` der Mesh3D-Vorlage nutzen es gleich; Custom Shader erhalten `sampleEnvironment(direction, roughness)` und `environmentIrradiance(normal)`. AO wirkt weiter. Budget: 2,2 MB je Environment, zwei Environments im Cache.

**Prüfung:** Testprojekt `bin-int/_agent/IblTest` (Windows, D3D12, RX 7800 XT): metallische und raue Kugelreihen (Roughness 0–1) zeigen zunehmende Unschärfe; Map mit Rotation 0° und 90° spiegelt die passenden Himmelsrichtungen wie der gleich gedrehte Panoramic-Sky-Hintergrund; erfasster Skybox-Shader und gleiche HDR-Map ergeben dasselbe Bild; Custom Shader und Standardshader stimmen überein. Aus: pixelgleich zum Stand vor der Änderung (Gradient- und Skybox-Material-Szene). Kosten Desktop 1080p: Meshpass +0,001 ms, Neuerfassung 0,20 ms GPU (6 × 0,003 ms Himmel + 0,178 ms Filter). Pixel 9a: läuft in allen Zuständen mit 60 fps (Frameintervall 16,6–16,7 ms, auch bei Neuerfassung in jedem Frame). Doctests für Serialisierung, Shader-Template und Texturbudget. Lokale/dynamische Reflection-Probes sind nicht umgesetzt und als nicht verfügbar dokumentiert.

**Abhängigkeiten:** [GFX-015 (erledigt)](Documentation/Engine-Core/3D-Asset-Workflow-Verification.md)

**Ausgangslage:** Skybox-Materialien und vereinfachtes Sky-Ambient existieren. Environment-Cubemap-Reflexionen werden ausdrücklich als noch nicht verfügbar genannt.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Shader.cpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`

**Anweisungen:**

1. Definiere ein Environmentasset mit Cubemap bzw. Panoramaimport und einer linearen HDR-Farbkonvention.
2. Berechne oder importiere vorgefilterte Roughness-Mips und die nötige BRDF-Hilfsfunktion/-LUT.
3. Integriere Specular-IBL und optionalen Diffuse-Anteil in das Standard-PBR.
4. Lege Fallback, Assetpruning und Qualitätsbudgets fest; starte ohne dynamische Reflection-Probes.
5. Prüfe metallische und raue Referenzkugeln bei verschiedenen Environmentrichtungen.

**Abnahme:**

- [x] Roughness verändert die Reflektionsunschärfe nachvollziehbar.
- [x] Reflexionen passen zu Orientierung und Farbraum des Environments.
- [x] Dynamische lokale Probes werden nicht fälschlich als mit implementiert ausgewiesen.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L127-L149) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L269)

<a id="task-gfx-023"></a>

### GFX-023 – Mehrere Spielansichten und Split Screen mit getrennten Viewzuständen unterstützen

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** belegt

**Ergebnis 14.12.2026:** [Kameraausgaben](Documentation/Engine-Core/3D.md#split-screen-and-camera-outputs) unterstützen bis zu acht geordnete 2D- und 3D-Ansichten mit eigenen Viewports, Tiefenpuffern und Effekten. Screen-UI und Audio-Listener bleiben gemeinsam. World-UI und Zeigereingaben berücksichtigen die jeweilige Ansicht. Texturziele sind nativ abrufbar.

**Prüfung:** Unter Windows ungleich große Ansichten mit einseitiger Vignette im Editor und in der Runtime geprüft. Der GPU-Test prüft zusätzlich Sprite-Overlay, Screen-UI, Texturziel und Reihenfolge per Pixelvergleich. Ein C#-Laufzeittest prüft Kameraauswahl, Projektion und Strahlen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.hpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Engine/src/Graphics/Renderer2D.cpp`
- `Funke:Github-Docs/Documentation/Known-Limitations.md`

**Anweisungen:**

1. Definiere Kamera-Viewport, Renderreihenfolge, Clear-Modus und RenderTarget als öffentliche Schnittstelle.
2. Isoliere per-View-Uniforms, Depth-, Shadow-, Postprocess- und temporäre Bufferzustände.
3. Render zwei Ansichten in getrennte Viewports und berücksichtige pro View Culling, Auflösung und Eingabekoordinaten.
4. Lege Screen-/World-UI- sowie AudioListener-Verhalten explizit fest.
5. Prüfe eine Kombination aus 2D, 3D, UI, Posteffects und unterschiedlich großen Viewports.

**Abnahme:**

- [x] Zwei aktive Kameras erzeugen gleichzeitig die definierten Ansichten.
- [x] Uniforms und Posteffekte einer Ansicht beeinflussen die andere nicht.
- [x] Mouse-/Screen-to-World-Abfragen verwenden den richtigen Viewport.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Known-Limitations.md) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Graphics/Renderer3D.hpp)

<a id="task-gfx-031"></a>

### GFX-031 – 3D-Character-Controller für einen definierten Basisspieler anbieten

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P1 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** GFX-030 (erledigt; siehe [Vertragsdokumentation](Documentation/Editor/Verified-Contracts-2026-11.md))

**Ausgangslage:** Ein dedizierter Character Controller wird nicht exponiert. Rigidbody-, Collider-, Raycast- und Triggerfunktionen existieren bereits.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp`
- `Funke:Funke-Engine/src/Physics3D/PhysicsSystem3D.cpp`
- `Funke:Funke-ScriptCore/Source/Funke/Scene/ComponentsPhysics3D.cs`

**Anweisungen:**

1. Definiere kapselbasiertes Bewegen, Bodenstatus, MaxSlope, StepHeight und Gravity-Vertrag für den ersten Umfang.
2. Nutze den passenden Jolt-Characterpfad und integriere ihn in FixedUpdate, Transform und Szenen-Lifecycle.
3. Ergänze Move-/Jump-/Grounded-API und einen minimalen Beispielcontroller.
4. Prüfe Treppen, schräge Flächen, niedrige Decken, bewegte Plattformen und Spawn in Überlappung.
5. Lege klar fest, wie dynamische Bodies, Teleports und Netzwerkreplikation später angebunden werden können.

**Abnahme:**

- [x] Die definierten Bewegungsfälle laufen bei unterschiedlichen Render-FPS stabil auf derselben Physikrate.
- [x] Kein dauerhaftes Festhängen an üblichen Treppen-/Kantenfixtures.
- [x] Plattform-/Slope-/Overlap-Grenzen sind dokumentiert statt als universell gelöst beworben.

**Stand 11.12.2026:** Neue Komponente **Character Controller 3D** (`CharacterController3DComponent`, serialisiert als `CharacterController3D`, Konflikt mit Rigidbody 3D und Collidern am selben Entity) auf Jolts `CharacterVirtual`. Vertrag: aufrechte Kapsel in Weltgrößen (Radius, Höhe, Center), Max Slope, Step Height (Treppen hoch und Abwärts-Snap), Skin Width, Gravity Scale, Interpolate; Bewegung nur im FixedUpdate nach dem Body-Sync und vor dem Jolt-Schritt (`PhysicsWorld3D::UpdateCharacters`), getrieben wird nur die Position. C#: `CharacterController3D.Move(velocity)` (bleibt bis zur Änderung, vertikaler Anteil ignoriert), `Jump(speed)` (nur wenn nach dem letzten Schritt geerdet), `IsGrounded`, `IsOnSteepGround`, `GroundNormal`, `Velocity`, `MoveVelocity`; Beispiel `Examples/CSharpScripting/CharacterController3DExample.cs`. Kinematische Plattformen tragen den Charakter, Spawn in Geometrie wird herausgedrückt, Script-Teleports setzen die Position ohne Sweep, Kind-Collider blockieren den eigenen Controller nicht, Layer folgen der Kollisionsmatrix-Zeile des Controllers. Nachweis: 12 doctest-Fälle `Character controller 3D: *` (Fallen/Gehen, Sprunghöhe, 0,2-m-Treppe und blockierende 0,5-m-Kante, Kachelfugen und Abbruchkante, 20° gegen 60°, niedrige Decke, Plattform, Spawn in Boden und Wand, gleiche Bahn bei 24/50/60/144/240 FPS auf 50 Hz, Lebenszyklus/Teleport/Kind-Collider, Layer, Serialisierung/Klon) und `CharacterController3DTests` (C#). Live-Runtime-Parcours (`Run.ps1 -App Runtime -FixedStep 30|60|144`, 50 Hz Physik): Treppe mit Abbruchkante, 20°-Rampe mit Plateau und 2-m-Kante, 60°-Rampe (blockiert, kein Aufstieg, Rückweg frei), 0,5-m-Stufe (blockiert, per Sprung überwunden), 12 Bodenkacheln mit Fugen und schräges Entlanggleiten an einer Wand bis über ihr Ende; die Logs aller Bahnen und Prüfpunkte waren bei 30, 60 und 144 FPS identisch, mit Interpolation bei 144 FPS stimmten die Endpositionen überein, kein Festhängen außerhalb der absichtlich blockierten Phasen. Dokumentierte Grenzen statt universeller Lösung: dynamische Bodies werden nicht geschoben und sehen den Controller nicht (kein Inner Body), Controller durchdringen einander, Teleports ohne Kollisionsprüfung, rotierende Plattformen drehen den Charakter nicht, Oben fest +Y, kein Rutschreibungs-Setting, keine Netzwerk-Hooks (benötigter Zustand und Korrekturweg beschrieben), Treppen kosten etwas horizontale Strecke, keine Bolt-API und keine Editor-Kapselumrisse. Siehe [Physics 3D](Documentation/Engine-Core/Physics-3D.md#character-controller-3d).

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/Physics-3D.md#L98-L101) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Physics3D/PhysicsWorld3D.cpp)

<a id="task-gfx-038"></a>

### GFX-038 – glTF-Morph-Targets einschließlich animierter Gewichte importieren und rendern

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [GFX-027 (erledigt)](Documentation/Editor/Performance-Remaining-2026-11.md)

**Ausgangslage:** glTF-Morph-Targets/Blendshapes werden nicht unterstützt. Bestehendes GPU-Skinning verarbeitet bereits Bones; Morphing muss geordnet davor oder integriert erfolgen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/MeshAsset.cpp`
- `Funke:Funke-Engine/src/Graphics/SkeletalAnimation.hpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`

**Anweisungen:**

1. Erweitere Importdaten um Positions-/Normal-/Tangentendeltas und Defaultgewichte.
2. Lese Animationchannels für Gewichte und definiere die Kombination mit Bone-Skinning.
3. Implementiere zunächst ein festgelegtes begrenztes Morphbudget mit CPU-Fallback oder Computeauswertung.
4. Expose Gewichte im Inspector und in C#; aktualisiere Bounds/Culling für deformierte Geometrie.
5. Prüfe Gesichtsausdrücke, mehrere Targets, negative/über-1-Gewichte nach Vertrag und Bone+Morph-Kombination.

**Abnahme:**

- [ ] Referenz-GLBs zeigen ihre gespeicherten und animierten Morphgewichte.
- [ ] Morphing verliert keine Schatten oder sichtbaren Randbereiche durch falsche Bounds.
- [ ] Budgetüberschreitung wird diagnostiziert und erzeugt keinen stillen Datenverlust.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L61-L65) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L265-L270)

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

<a id="task-gfx-043"></a>

### GFX-043 – GPU-Partikelsimulation als zusätzlichen begrenzten Backendpfad bauen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** dokumentiert

**Abhängigkeiten:** [QAL-006](Documentation/Editor/Testing.md#verified-desktop-ci-run)

**Ausgangslage:** 3D-Partikel werden auf der CPU simuliert. GPU-Simulation fehlt; das vorhandene GPU-Skinning ist eine andere Funktion und darf nicht als Partikelsimulation gezählt werden.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Components/Graphics/ParticleSystem3DComponent.cpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`
- `Funke:Funke-Engine/src/Systems/Particle3DUpdateSystem.cpp`

**Anweisungen:**

1. Definiere einen kompatiblen Kernumfang für Emit, Lebenszeit, Gravity/Drag und Kurven ohne zunächst jedes CPU-Feature zu duplizieren.
2. Implementiere GPU-Pool, Alive-/Dead-Listen und Computeupdate mit begrenzten Buffergrößen.
3. Verbinde Simulation und instanziertes Rendering ohne regelmäßiges vollständiges CPU-Readback.
4. Erhalte CPU-Fallback und kennzeichne nicht unterstützte Module im Inspector.
5. Vergleiche visuelle/statistische Ergebnisse sowie CPU-/GPU-Zeit für feste Lastszenen.

**Abnahme:**

- [ ] Große Partikellasten bewegen sich ohne CPU-Update jedes einzelnen Partikels.
- [ ] Budgetgrenzen und Device-Limits werden sauber behandelt.
- [ ] Die Dokumentation nennt ausdrücklich, welche Module im GPU-Pfad verfügbar sind.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Components/Graphics/ParticleSystem3DComponent.cpp#L90-L117) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Github-Docs/Documentation/Engine-Core/3D.md#L270)

<a id="task-gfx-053"></a>

### GFX-053 – Standardmodell für Spielfiguren mit Körper, Trefferzonen und Sensoren anbieten

**Komplexität:** K4 · **Status:** offen · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** Aus der Prüfung der externen Bewertung vom 16.12.2026 (Arbeitsstand nach `700a8ac3`), per Codelektüre bestätigt, nicht reproduziert.

**Abhängigkeiten:** GFX-031 (erledigt).

**Ausgangslage:** Der Character Controller 3D hat keinen Body in der Physikwelt. Raycasts, ShapeCasts, Trigger und dynamische Bodies sehen ihn nicht, zwei Controller durchdringen einander, dynamische Bodies werden nicht geschoben. Bei Compound-Collidern wird der ganze Body nur Sensor, wenn alle Collider Trigger sind (`settings.mIsSensor = allTriggers`); ein fester Körper mit eigenem Sensorbereich unter demselben Rigidbody geht nicht. Beides ist dokumentiert.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3DCharacters.cpp`
- `Funke:Funke-Engine/src/Physics3D/PhysicsWorld3DBodies.cpp`
- `Funke:Github-Docs/Documentation/Engine-Core/Physics-3D.md` (Abschnitt „Not solved")

**Anweisungen:**

1. Gib dem Controller über Jolts Inner Body (`mInnerBodyShape`) Präsenz in Abfragen und Triggern, mit Ausschluss aus den eigenen Sweeps.
2. Lege fest, ob und wie stark der Controller dynamische Bodies schiebt (`mMaxStrength`) und ob Controller einander blockieren.
3. Erlaube Trigger-Collider neben festen Collidern unter einem Rigidbody, zum Beispiel als eigenen Sensor-Body, der dem Besitzer folgt.
4. Beschreibe das empfohlene Figurenmodell (Körper, Trefferzonen, Sensoren) mit einem Beispiel.

**Abnahme:**

- [ ] Raycast und Trigger treffen eine Controller-Figur; zwei Controller blockieren einander gemäß Vertrag.
- [ ] Ein Rigidbody mit festem Collider und Trigger-Collider liefert Kollisions- und Triggerereignisse getrennt.
- [ ] Die bestehenden 12 Controller-Tests bestehen weiter.

<a id="task-gfx-056"></a>

### GFX-056 – Reflexionen der Szene: Screen-Space-Reflexionen und planare Spiegelung

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** durch Test belegt

**Stand 18.12.2026:** Neue Komponente **Planar Reflection** (`PlanarReflectionComponent`, Szenenschlüssel `PlanarReflection`: `resolutionScale` 0,5, `clipOffset` 0,05, `layerMask` alle Physik-Layer, `includeParticles` true; C# `PlanarReflection` + Funke.Native-Spiegel `NativePlanarReflection`). `Renderer3D::RenderScene` zeichnet vor den Meshes je Kamera und Frame die an der Ebene gespiegelte Szene (Sky inkl. Skybox-Material, Meshes inkl. `fn vertex`, optional Partikel) mit schräger Near-Ebene in ein eigenes RGBA8-Ziel (`Funke-Engine/src/Graphics/Renderer3DReflections.cpp`); der Spiegelpass nutzt Lichter, Schattenkaskaden und Render-Origin der Hauptansicht und zeichnet die Schattenkarten des Frames, die Hauptansicht überspringt dann ihre Schattenpässe. Mesh3D-Shader lesen das Bild mit `// @reflection` über `sampleReflection(screenUV) -> vec3` (Display-sRGB wie `sampleSceneColor`) und `hasReflection()` (Gruppe 3), opak wie transparent und zusammen mit `@sceneInputs`. Screen-Space-Reflexionen als Projekteinstellung `screenSpaceReflections` Off/Low/High (`Renderer3DScreenSpaceReflections.cpp`): glänzende opake Flächen des Standardshaders (Rauheit < 0,6) werden nach dem opaken Pass erneut über `fs_ssr` gezeichnet, das über die Szenentiefe marcht und den Himmels-/Environment-Spiegelanteil ersetzt; Fehlstrahlen und Bildränder blenden zum Himmel/Environment zurück. Beide standardmäßig aus. Nachweise: `Tests/Funke-Engine-Tests/src/ReflectionTests.cpp` (Spiegelgeometrie und schräge Clip-Ebene, Parser, Serialisierung, GPU-Test: Spiegelbild des roten Würfels im `@reflection`-Wasser, unbenutzte Planar Reflection und Kamera unter der Ebene pixelgleich zur Szene ohne Komponente, SSR-Boden unter dem Würfel rot, SSR Off wiederholt pixelgleich); Engine-Suite inkl. GPU, Editor- und C#-Suite grün. Testprojekt `bin-int/_agent/ReflectTest` (Screenshots in `Evidence/`), Brandung-Kopie `bin-int/_agent/BrandungReflect` (Planar Reflection bei y = 0, `sampleReflection` in `Ocean.body.wgsl`): Kisten und Strand spiegeln sich im Ozean. Kosten: Desktop RX 7800 XT 1440p Brandung +0,26 ms Sky + 0,07 ms Meshes + 0,01 ms Partikel GPU, Schattenpass unverändert (0,29 ms), Testszene +2 Draw Calls; SSR 0,5 ms. Pixel 9a (Perfetto `gpu.renderstages`): Planar 60 fps gehalten, GPU-Busy 4,2–5,0 ms je Frame in beiden Zuständen (Taktschwankung größer als Differenz), +11 Renderstufen je Frame; SSR High 6,8–7,3 ms statt 3,3–4,3 ms. Nicht geprüft: Web-Export, Bolt-Binding der Komponente, C#-Eigenschaft für die SSR-Einstellung (nur Projekt/Editor/C++). [Reflections](Documentation/Engine-Core/3D.md#reflections)

**Abhängigkeiten:** [GFX-055](#task-gfx-055) (Szenenfarbe/-tiefe für transparente Shader); [GFX-022](#task-gfx-022) liefert den Environment-Fallback.

**Ausgangslage:** Glänzende Oberflächen spiegeln nur den Himmel (Sky-Ambient bzw. Fresnel-Himmelsreflexion). Es gibt weder Screen-Space-Reflexionen noch eine Spiegelung über eine zweite Kameraansicht. Auf dem Ozean erscheinen schwimmende Objekte und der Strand daher nie im Wasser.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3D.cpp`, `Renderer3DResources.cpp`
- Kamera- und Viewzustand (Mehrfachansichten aus GFX-023)
- Shader-Prelude und Mesh3D-Target (`Funke:Funke-Engine/src/Graphics/Shader.cpp`)
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`, `Custom-Shaders.md`

**Anweisungen:**

1. **Planare Reflexion (zuerst):** Komponente oder Materialoption „Planar Reflection“ für eine Ebene (Wasser, Spiegel, nasser Boden). Die Szene wird an der Ebene gespiegelt mit Clip-Ebene in ein Rendertarget gezeichnet (einstellbare Auflösung, Layermaske, ohne Partikel/UI wählbar). Mesh3D-Shader lesen es über `sampleReflection(uv)`; Verzerrung durch Wellennormalen ist Sache des Shaders. Höchstens eine aktive Ebene pro Kamera als Startbudget.
2. **Screen-Space-Reflexionen (danach):** Raymarch über die Szenentiefe für opake und transparente glänzende Flächen; Fallback auf Himmel bzw. Environment-Cubemap, wo der Strahl den Bildschirm verlässt; Kanten ausblenden.
3. Beide Verfahren getrennt abschaltbar, Standard aus; bestehende Szenen bleiben pixelgleich.
4. Grenzen dokumentieren: SSR zeigt nur Sichtbares, planare Reflexion nur für ebene Flächen und kostet einen zweiten Szenendurchgang.
5. Kosten (CPU-Draw-Calls und GPU-Zeit) auf Desktop und Android messen.

**Abnahme:**

- [x] In der Ozeanszene spiegeln sich schwimmende Objekte und der Strand im Wasser (planare Reflexion, Screenshot).
- [x] SSR zeigt auf einem glänzenden Boden die Objekte darüber und blendet am Bildrand sauber aus.
- [x] Ohne aktivierte Reflexionen ist die Ausgabe pixelgleich; die Mehrkosten mit Reflexion sind gemessen dokumentiert.

<a id="task-gfx-057"></a>

### GFX-057 – Eigene Compute-Shader mit Storage-Buffern und -Texturen anbieten

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P2 · **Art:** Ausbau · **Belegstatus:** durch Test belegt

**Stand 18.12.2026:** Neues Target `// @target Compute` (`ShaderTarget::Compute`, Kernels aus `@compute @workgroup_size(<Literale>) fn <name>`, mehrere pro Datei). Neue Property-Typen `storageTexture <r32float|rgba16float|rgba32float> [read|write|read_write]` und `buffer <WGSL-Typ> [read|read_write]`; Compute bindet Gruppe 0 (`globals`, `params`, Texturen ab 2, Storage ab 32), Mesh3D liest dieselben Deklarationen nur lesend in Gruppe 1 (Textur + Sampler bzw. `var<storage, read>`). Laufzeitobjekte `RenderTexture`/`ComputeBuffer` und `ComputeShader` (C#, `Funke-ScriptCore/Source/Funke/Graphics/ComputeShader.cs`, Interop-Layout 80); `Material.SetTexture(name, RenderTexture)`/`SetBuffer` (nicht serialisiert). `ComputeShaders::FlushPendingDispatches` (`Funke-Engine/src/Graphics/ComputeShader.cpp`) zeichnet alle Dispatches in Aufrufreihenfolge in einen Compute-Pass nach dem Szenen-Update und vor allen Kameras auf (`Application.cpp`); jeder Dispatch behält seine Parameter (Uniform-Ring mit dynamischem Offset). Fehler (Format, Zugriff, Stride, fehlende Ressource, Aliasing, Workgroup-/Bindungsgrenzen) werden mit Zeile gemeldet bzw. einmal geloggt und der Dispatch übersprungen. Nachweise: `Tests/Funke-Engine-Tests/src/ComputeShaderTests.cpp` (Parser, Fehlerzeilen, `ValidateFile` inkl. Pipeline-Erzeugung, GPU-Test: Compute schreibt r32float-Textur und Buffer, zwei Mesh3D-Shader verschieben Würfel im selben Frame, Wert pro Frame geändert); Engine-Suite inkl. GPU 1277/1277, C# 852/852, Skills ok. FFT-Ozean `bin-int/_agent/FftOcean` (Spektrum → 8+8 Stockham-IFFT-Pässe → Displacement-/Normalentextur → Mesh3D-Wasser): Desktop RX 7800 XT 0,078 ms GPU für den Compute-Pass (Frame-Trace-Zeitstempel); Pixel 9a (Mali-G715, Vulkan) 60 fps bei 1 und 8 Simulationen pro Frame, 27,0/51,3 ms bei 32/64 → ca. 0,76 ms pro Simulation. Nicht geprüft: Web-Export (Browser-Lauf), Bolt-Binding (fehlt), Material-Inspector-Darstellung der Storage-Properties nur per Code. [Compute shaders](Documentation/Engine-Core/Custom-Shaders.md#compute-shaders)

**Ausgangslage:** Custom Shader kennen nur die Targets Mesh3D, Sprite2D, UI, PostProcess und Skybox; eine Compute-Stufe fehlt (`funke-shader-targets`: „No geometry, tessellation or compute stage“). Intern nutzt die Engine Compute bereits (GPU-Skinning). Ein realistischer offener Ozean wird üblicherweise per FFT auf der GPU berechnet; im Ozeanprojekt blieb nur eine Summe einzelner Wellen im Vertex-Shader. Dasselbe fehlt für GPU-Simulationen, Heightfields und prozedurale Texturen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3DInternal.hpp`, `Renderer3DResources.cpp` (vorhandene Compute-Pipeline des Skinnings)
- `Funke:Funke-Engine/src/Graphics/Shader.cpp` (Header-Direktiven, Validierung, `funke validate`)
- C#-API für Materialien/Texturen (`Funke-ScriptCore`), Bolt-Binding
- `Funke:Github-Docs/Documentation/Engine-Core/Custom-Shaders.md`, Skills `funke-shader-authoring`, `funke-shader-targets`

**Anweisungen:**

1. Neues Shader-Target `Compute` (WGSL `@compute`, feste Workgroup-Größe aus dem Shader) mit Validierung durch `funke validate`.
2. GPU-Ressourcen als Assets bzw. Laufzeitobjekte: `RenderTexture` mit Storage-Zugriff (r32float, rgba16float, rgba32float) und typisierte Storage-Buffer. Beide in Mesh3D-Shadern (Vertex und Fragment) als Material-Eigenschaft bindbar.
3. Dispatch aus C# (`ComputeShader.Dispatch(x, y, z)` mit Parametern) mit klarer Reihenfolge im Frame: vor dem Rendern der Szene, Barrieren durch die Engine.
4. Plattformgrenzen festlegen: WebGPU-Limits (Workgroup-Größe, Storage-Texturformate) auf Desktop, Android und Web prüfen; bei fehlender Unterstützung klare Fehlermeldung statt stillem Ausfall.
5. Referenzbeispiel: FFT-Ozean (Spektrum → IFFT → Displacement- und Normalentextur, vom Wasser-Mesh3D-Shader gelesen) als Doku-Rezept bzw. Beispielprojekt.
6. Ausdrücklich nicht Teil der Aufgabe: Readback auf die CPU im selben Frame, Async Compute.

**Abnahme:**

- [x] Ein Compute-Shader schreibt eine Textur, die ein Mesh3D-Shader im selben Frame als Displacement liest (Test mit bekanntem Muster).
- [x] Das FFT-Ozeanbeispiel läuft auf Desktop und auf dem Android-Referenzgerät; Kosten gemessen.
- [x] `funke validate` meldet falsche Bindungen und nicht unterstützte Formate.

<a id="task-gfx-059"></a>

### GFX-059 – Indirektes Licht (Licht-Bounce) in einem begrenzten Verfahren ergänzen

**Komplexität:** K4 · **Status:** teilweise erledigt · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** Nutzerbericht (Ozean-/Strandszene, 18.12.2026)

**Abhängigkeiten:** sinnvoll nach [GFX-058](#task-gfx-058) (AO) und [GFX-022](#task-gfx-022) (Environment-Licht).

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

<a id="task-gfx-062"></a>

### GFX-062 – Lokale Reflection Probes als Rückfall für Screen-Space-Reflexionen anbieten

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P2 · **Art:** Dokumentierte Grenze · **Belegstatus:** im Code und in Screenshots belegt; Renderingvergleich mit einem Path-Tracing-Video in der Testszene „Courtyard“ (22.12.2026)

**Abhängigkeiten:** baut auf [GFX-022](#task-gfx-022) (Environment-Vorfilterung) und [GFX-056](#task-gfx-056) (SSR) auf; unabhängig von [GFX-061](#task-gfx-061).

**Ausgangslage:** Trifft ein SSR-Strahl nichts, bleibt die Spiegelung von Himmel oder Environment stehen. Spiegelwürfel und Metallkugeln in einem umbauten Hof zeigen deshalb an Vorder- und Unterseiten glatte Himmels- und Bodenfarbe statt der Wände, Bögen und Vorhänge außerhalb des Bildes. Lokale Probes gibt es nicht. Planare Spiegelung hilft nur bei ebenen Flächen.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3DEnvironment.cpp` (Vorfilterung nach Roughness)
- `Funke:Funke-Engine/src/Graphics/Renderer3DScreenSpaceReflections.cpp` (Rückfall bei Fehltreffern)
- `Funke:Funke-Engine/src/Graphics/Shaders/Mesh.hpp` und `CustomShader.cpp` (Environment-Spiegellicht, im Gleichschritt halten)
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`
- Testszene: lokales Projekt `Funke/Projects/Courtyard` (`Tests/Input/views.json` rendert alle Blickpunkte, `cost.json` misst GPU-Pässe)

**Anweisungen:**

1. Eine Komponente mit Boxvolumen, Überblendung und Priorität definieren. Aufnahme einmalig, auf Anforderung aus Script und optional zeitlich verteilt.
2. Aufgenommene Cubemaps mit der vorhandenen Vorfilterung verarbeiten und mit Box-Projektion abtasten.
3. Rückfallkette SSR → lokale Probe → Environment → Himmel festlegen, ohne Licht doppelt zu zählen.
4. Budget für Anzahl, Auflösung und Speicher sowie Verhalten bei Szenenwechsel und Export festlegen.

**Abnahme:**

- [x] Ein Spiegelwürfel im Hof zeigt Wände außerhalb des Bildes an plausibler Stelle; beim Kameraschwenk springt der Übergang zwischen SSR und Probe nicht sichtbar.
- [x] Ohne Probe bleibt das Bild unverändert.
- [x] GPU-Zeit für Aufnahme und Abtastung sowie Speicher sind gemessen und dokumentiert.

**Ergebnis 22.12.2026:** Komponente `ReflectionProbe` (Box mit Versatz, Überblendung, Priorität, Intensität, Layer-Maske; Aufnahme einmalig, per Intervall oder `Capture()`, Wiederholungen eine Seite pro Bild). GPU-Test: Eine Markierung hinter der Kamera erscheint im Spiegelwürfel auf allen sechs Seiten an der berechneten Stelle, auch mit versetzter Box; eine Szene ohne wirksame Probe ist pixelgleich. Im Courtyard zeigen Spiegelwürfel und Kugeln Bögen, Banner und Himmel. RX 7800 XT, 2560 × 1440, MSAA 4x, sieben Probes: 0,3 bis 0,4 ms Abtastung, 0,09 ms plus rund 0,6 ms Schatten je aufgenommener Seite, 0,2 ms Filterung, 4,2 MB je Probe. Höchstens acht Probes je Kamera. Android nicht gemessen, kein Bolt-Wrapper.

<a id="task-gfx-063"></a>

### GFX-063 – Indirektes Licht und Himmelsverdeckung außerhalb des Bildes über ein Irradiance-Volume ergänzen

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** im Code und in Screenshots belegt; Renderingvergleich mit einem Path-Tracing-Video in der Testszene „Courtyard“ (22.12.2026)

**Abhängigkeiten:** Folgeauftrag zu [GFX-059](#task-gfx-059).

**Ausgangslage:** Das vorhandene Screen-Space-Verfahren kennt nur sichtbare Flächen. Licht von Wänden außerhalb des Bildes fehlt, und das Himmelslicht wird nur durch AO mit begrenztem Radius abgeschattet, nicht durch Gewölbe und Decken. Innenräume brauchen deshalb ein von Hand gesenktes Environment-Licht und wirken im Schatten flach. Leuchtende Materialien erhellen ihre Umgebung nur, solange sie im Bild sind; die Testszene setzt dafür ersatzweise Punktlichter.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Renderer3DIndirect.cpp`
- `Funke:Funke-Engine/src/Graphics/Shaders/Mesh.hpp` und `CustomShader.cpp` (diffuses Umgebungslicht)
- `Funke:Github-Docs/Documentation/Engine-Core/3D.md`
- Testszene: lokales Projekt `Funke/Projects/Courtyard` (`Tests/Input/views.json` rendert alle Blickpunkte, `cost.json` misst GPU-Pässe)

**Anweisungen:**

1. Gebackenes Volume (statisch) und zur Laufzeit verteilt aktualisierte Probes vergleichen; bewegte Sonne und veränderliche Geometrie als Kriterien verwenden. Kein volles Echtzeit-GI.
2. Je Probe diffuses Licht und Himmelssichtbarkeit speichern, einschließlich leuchtender Materialien.
3. Durchscheinen durch dünne Wände begrenzen, etwa über Sichtbarkeitsdaten je Probe.
4. Zusammenspiel mit Screen-Space-Licht und AO festlegen, sodass nichts doppelt gezählt wird.

**Abnahme:**

- [x] Eine Arkade mit Gewölbe ist ohne szenenweise gesenktes Environment-Licht dunkler als der offene Hof.
- [x] Zurückgeworfenes Licht bleibt beim Wegdrehen der Kamera von der Lichtquelle erhalten.
- [x] Ausgeschaltet ist die Ausgabe pixelgleich; GPU-Zeit, Speicher und Bake- oder Aktualisierungskosten sind dokumentiert.

**Ergebnis 22.12.2026:** Neue Komponente **Light Probe Volume** (`LightProbeVolume`): bis zu vier Boxen mit zusammen 1000 Probes je Kamera, zur Laufzeit verteilt aufgenommen.

- **Vergleich gebacken / Laufzeit:** Gebackene Daten kosten keine Aktualisierung, brauchen aber Backschritt und Datei und stimmen bei bewegter Sonne oder veränderter Geometrie nicht mehr. Gewählt wurden Laufzeit-Probes, die nach drei Runden ruhen; eine stehende Szene zahlt danach keine Aufnahmekosten.
- **Gespeichert** werden je Probe Licht und Himmelssichtbarkeit um sechs Achsen sowie Abstände zu Flächen Richtung aller 26 Nachbarn gegen Durchscheinen.
- **Zusammenspiel:** Das Volume ersetzt Himmels- und Environment-Licht. AO wirkt weiter darauf, Screen-Space-Licht ergänzt nur, was heller als die Probes ist, Reflection Probes haben Vorrang.
- **Belegt:** GPU-Test „GPU light probe volume darkens a vault…“ (Gewölbe dunkler als offener Boden, Leuchtblock außerhalb des Bildes, dünne Wand, Fläche außerhalb der Box pixelgleich, eigener Shader gleich dem Standardmaterial). Im Courtyard läuft das Environment-Licht mit 1,0 statt 0,6; Weg- und Zurückdrehen der Kamera ändert das Bild um höchstens eine Farbstufe.
- **Kosten** (RX 7800 XT, 2560 × 1440, MSAA 4x): Mesh-Pass 2,3 → 4,1 ms, je aufgenommener Probe rund 1 ms, Filter rund 0,5 ms je Frame; 64 KB fest, rund 1 MB während der Aufnahme.
- **Offen:** Messung auf Android; volumetrischer Nebel nutzt die Probes nicht; Bolt-Wrapper fehlt.

<a id="task-gfx-066"></a>

### GFX-066 – Szene bis nach dem Postprocessing in linearem HDR halten und erst danach Tone Mapping anwenden

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P3 · **Art:** Dokumentierte Grenze · **Belegstatus:** im Code belegt; Renderingvergleich mit einem Path-Tracing-Video in der Testszene „Courtyard“ (22.12.2026)

**Ausgangslage:** Tone Mapping läuft im Meshshader, danach arbeiten alle Effekte mit begrenzten Anzeigefarben. Bloom unterscheidet deshalb eine helle Wand kaum von einer Lichtquelle, und Nebel oder Streulicht müssen die ACES-Kurve zurückrechnen, was oberhalb von Weiß Information verliert. SSR und indirektes Licht tun dies an eigenen Stellen ebenfalls.

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Graphics/Shaders/Mesh.hpp` (`toneMap`, `encodeOutput`)
- `Funke:Funke-Engine/src/Graphics/CustomShader.cpp` (`fnk_toneMap`)
- `Funke:Funke-Engine/src/Graphics/Renderer3DScreenSpaceReflections.cpp`, `Renderer3DIndirect.cpp`
- `Funke:Funke-Engine/src/Graphics/PostProcessing/PostProcessorEffects.cpp`
- Testszene: lokales Projekt `Funke/Projects/Courtyard` (`Tests/Input/views.json` rendert alle Blickpunkte, `cost.json` misst GPU-Pässe)

**Anweisungen:**

1. Zielvertrag festlegen: welche Pässe linear arbeiten, wo UI, 2D-Sprites und `unlit`-Shader eingemischt werden und was `screenColor` und `sampleSceneColor` liefern.
2. Als Projekteinstellung einführen; bestehende Projekte und PostProcess-Shader behalten ihr Verhalten.
3. MSAA-Auflösung bei sehr hellen Kanten und den Speicherbedarf auf Mobilgeräten prüfen.

**Abnahme:**

- [x] Bei gleicher Anzeigehelligkeit überstrahlt eine starke Lichtquelle sichtbar mehr als eine weiße Wand.
- [x] Bestehende Projekte rendern ohne Umstellung pixelgleich.
- [ ] Kosten sind auf Desktop und Android gemessen. (Desktop gemessen, Android offen)

**Ergebnis 22.12.2026:** Projekteinstellung `hdrSceneColor` (Standard aus). Umgesetzt ist kein rein lineares Ziel, sondern eine umkehrbare Kodierung: Das RGBA16F-Ziel behält Anzeigefarben, Licht über Weiß steht darin als Vielfaches von Weiß. Dadurch mischen sich Himmel, `unlit`, Partikel und World-UI wie bisher; Bloom rechnet in linearem Licht vor dem Tone Mapping, danach folgen Anzeigefarben, auch in `screenColor`. GPU-Test: Neben einem weißen Würfel unter Licht 20 und 200 ist der Schein ohne HDR gleich (1 und 1 von 255), mit HDR 163 und 249; ohne Bloom ist das Bild identisch. Kosten auf der RX 7800 XT bei 2560 × 1440 rund 0,01 ms. **Offen:** Messung auf Android.

<a id="task-net-007"></a>

### NET-007 – Interest Management für große Multiplayerwelten ergänzen

**Komplexität:** K4 · **Status:** offen · **Priorität:** P3 · **Art:** Ausbau · **Belegstatus:** vorgeschlagen

**Abhängigkeiten:** NET-006 (erledigt; siehe [Synchronisierte Szenen](Documentation/Packages/Input-Networking-Contracts.md#net-006--synchronisierte-szenen-und-late-join))

**Voraussetzungen:** Pakettests und lokale Mehrprozessprüfung; reale Internet-/Browserläufe separat.

**Ausgangslage:** Die geprüfte Transformversendung verteilt Updates an Clients; eine allgemeine räumliche Relevanzfilterung wurde nicht nachgewiesen.

**Dateien und Einstiegspunkte:**

- `Funke-PackageRegistry:packages/Funke.Networking/Source/Internal/NetworkObjects.cs`
- `Funke-PackageRegistry:packages/Funke.Networking/Source/Internal/NetSession.cs`

**Anweisungen:**

1. Prüfe vorhandene Observer-/Relevanzmechanismen und definiere bei Fehlen eine serverseitige Observer-Abstraktion.
2. Implementiere zunächst einen räumlichen Gridfilter mit Hysterese und einem expliziten AlwaysRelevant-Pfad.
3. Synchronisiere Sichtbarkeitswechsel mit Spawn/Despawn beziehungsweise Ruhe-/Wiedereintrittssemantik, einschließlich Ownership.
4. Messe Bandbreite, Serverzeit und Speicher gegenüber dem bisherigen Broadcast bei gleicher Welt.
5. Teste schnell bewegte Spieler, Teleports, Szenenwechsel und Objekte an Zellgrenzen.

**Abnahme:**

- [ ] Clients erhalten nur zulässige und relevante Objektdaten nach der definierten Policy.
- [ ] Eintritt/Austritt erzeugt keine verlorenen oder doppelten Objekte.
- [ ] Die gewählte Last zeigt nachvollziehbare Einsparungen oder die Optimierung wird entsprechend eingegrenzt.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Networking/README.md) · [Beleg 2](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/0fa5a15540073926e3784e1eb3d92eb011ccf6f7/packages/Funke.Networking/Source/Internal/NetworkObjects.cs)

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

**Abhängigkeiten:** [QAL-014](#task-qal-014)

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

<a id="task-qal-026"></a>

### QAL-026 – Beta-Kompatibilität, ABI und Datenmigration als überprüfbare Releaseverträge definieren

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P1 · **Art:** Ausbau · **Belegstatus:** belegt

**Stand 22.12.2026:** Abgenommen. In [CI-Lauf 49819175446](https://github.com/Ben-Scr/Funke/actions/runs/49819175446) (16.12., `83f282d3`) wiesen Linux-x64 und macOS-arm64 die Fälle `native-reject-before-load` vor dem Laden ab (alter Engine-Hash, fremde Architektur; je 2/2). Der Nebenbefund zu macOS-Bundles ist behoben: `PackageHost` sucht in `Contents/Resources/Packages`, und `SignMacBundleAndStampPackages` trägt nach dem Signieren den neuen Engine-Hash ein. Ein exportiertes macOS-Spiel mit nativem Paket wurde nicht gestartet.

**Stand 13.12.2026:** Native Pakete für ein anderes Betriebssystem oder eine andere CPU werden vor dem Laden abgewiesen; [Kompatibilitätsvertrag](Documentation/Reference/Release-Compatibility.md) und maschinenlesbare Matrix werden von einem Enginetest gegen echte Altstände geprüft.

**Stand 14.12.2026:** Umgesetzt, aber noch nicht auf Linux/macOS ausgeführt: `PackageHost.cpp` ermittelt die geladene Engine per `dladdr`, hasht sie wie `WriteNativeAbi.py` und weist abweichende Pakete auf allen Desktopplattformen vor dem Laden ab. Neue Matrixfälle für Linux-x64 und macOS-arm64 (alter Engine-Hash, fremde Architektur), ein Wächter gegen stilles Überspringen (mindestens 2 Fälle je Plattform) und eigene CI-Schritte in beiden Lanes. Windows: Engine-Suite 1175/1175; Linux-TU per WSL-g++ syntaktisch geprüft. Abnahme erst nach einem echten CI-Lauf. Nebenbefund: exportierte macOS-Bundles finden native Pakete nicht (`CreateMacAppBundle` legt `Packages/` unter `Contents/Resources`, PackageHost sucht in `Contents/MacOS/Packages`), und `codesign --force --deep` ändert danach den Engine-Hash.

- [x] Die `.funkeabi`-Engine-Fingerprintprüfung (engine_sha256) unter Linux/macOS-Desktop durchsetzen; dort wurde bis dahin nur die Architektur geprüft. Den laufenden Engine-Pfad per dladdr ermitteln und an WriteNativeAbi.py angleichen. Danach die Matrixfälle `native-reject-before-load` auf Linux-x64/macOS-arm64 in CI ausführen.

**Abhängigkeiten:** EDT-011 (erledigt; siehe [Vertragsdokumentation](Documentation/Editor/Verified-Contracts-2026-11.md)), EDT-019 (erledigt; siehe Vertragsdokumentation)

**Voraussetzungen:** Benötigt mindestens einen archivierten älteren Engine-/Paket-/Projektstand für echte Kompatibilitätsfälle; ohne ihn ist nur die neue Vertragsprüfung abnehmbar. Matrixbuilds zusätzlich.

**Ausgangslage:** Versionmetadaten, Native-ABI-Dateien, SemanticVersion und Paketlocks existieren; der Audit hat keine über mehrere öffentliche Releases bewiesene Upgrade-/Kompatibilitätsgarantie festgestellt. Bestehende Mechanismen müssen zuerst geprüft werden.

**Dateien und Einstiegspunkte:**

- `Funke:Version.props`
- `Funke:Funke-Engine/src/Core/EngineAbi.hpp`
- `Funke:scripts/packages/WriteNativeAbi.py`
- `Funke:Tests/Funke-Engine-Tests/src/EngineAbiTests.cpp`
- `Funke:Funke-Engine/src/Packages/SemanticVersion.cpp`
- `Funke:CHANGELOG.md`
- `Funke:Github-Docs/Documentation/Packages/Package-System.md`

**Anweisungen:**

1. Inventarisiere vorhandene Versions-/ABI-/Projektformatprüfungen und dokumentiere deren tatsächliche Grenzen, statt ein zweites konkurrierendes Versionssystem einzuführen.
2. Definiere nachvollziehbare Regeln für kompatible Fixes, API-/ABI-Brüche, Projekt-/Szenenformatmigration und unterstützte Beta-Upgrades.
3. Prüfe native Paketmetadaten gegen Engineversion, Architektur und ABI; lehne nachweislich inkompatible Binärpakete mit klarer Meldung vor dem Laden ab.
4. Übernimm die konkreten Native-Script-Nachweise aus EDT-011 und Scene-/Prefab-Migrationsnachweise aus EDT-019; ergänze echte Altpaketfixtures und eine integrierte Release-Kompatibilitätsmatrix. Baue keine zweite Szenenmigration.
5. Verknüpfe die Verträge mit Release Notes und einer maschinenlesbaren Kompatibilitätsmatrix.
6. Halte spielseitige SaveData-Migration aus EDT-020 als eigenen Vertrag getrennt von Engine-/Projektformaten.

**Abnahme:**

- [x] Ein absichtlich inkompatibles Paket wird vor nativer Ausführung eindeutig abgewiesen.
- [x] Mindestens ein tatsächlicher erlaubter Upgrade-/Migrationsfall sowie ein verbotener Fall sind geprüft.
- [x] Die Dokumentation verspricht nur die getesteten Kompatibilitätsrichtungen; bestehende Versionierungsmechanismen bleiben konsistent.

**Quellen:** [Beleg 1](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Version.props) · [Beleg 2](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Funke-Engine/src/Core/EngineAbi.hpp) · [Beleg 3](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/scripts/packages/WriteNativeAbi.py) · [Beleg 4](https://github.com/Ben-Scr/Funke/blob/ed9552a2e0a8269dd6d5322271fae0983c3b5ad9/Tests/Funke-Engine-Tests/src/EngineAbiTests.cpp)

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

<a id="task-wld-006"></a>

### WLD-006 – Gestreamte Szenen in eine gemeinsame Simulations- und Renderwelt einbinden

**Komplexität:** K4 · **Status:** erledigt · **Priorität:** P1 · **Art:** Dokumentierte Grenze · **Belegstatus:** Aus der Prüfung der externen Bewertung vom 16.12.2026 (Arbeitsstand nach `700a8ac3`), per Codelektüre bestätigt, nicht reproduziert.

**Ausgangslage:** Der Streamer lädt über `SceneChunkSource` eine additive Szene pro Grid-Zelle. Jede Szene hat ihre eigene Jolt-Welt; ein Spieler in einer persistenten Szene kollidiert nicht mit Collidern einer Chunk-Szene. Der 3D-Renderer sammelt Lichter aus der Registry der gerade gerenderten Szene; eine Sonne in der globalen Szene beleuchtet die Chunk-Szenen nicht, Schattenlisten entstehen ebenfalls je Szene.

**Stand 22.12.2026:** Gewählt wurde Weg 1: Alle geladenen Szenen gehören einer Simulations- und Renderwelt an. Jede Szene behält ihre `PhysicsWorld3D` als Besitzer der eigenen Bodies, Joints und Charaktere; dahinter liegt eine gemeinsame Jolt-Simulation mit einem Schritt je Tick. Kontakte und Abfragen nennen die Szene beider Seiten. Der Renderer sammelt Lichter und Schattenwerfer über alle Szenen einer Ansicht. Losgelöste Szenen (Vorschauen) bleiben getrennt. Tests: `AdditiveScenePhysics3DTests.cpp`, `AdditiveSceneLightingTests.cpp`. Ein Testspiel (`bin-int/_agent/ChunkWalk`) lief im echten Player über drei Chunks. **WLD-005:** Ein Ursprungswechsel muss nun die gemeinsame Simulation einmal für alle Szenen verschieben statt je Szene. Vertrag: [Szenen](Documentation/Engine-Core/Scenes.md#what-loaded-scenes-share).

**Dateien und Einstiegspunkte:**

- `Funke:Funke-Engine/src/Physics3D/PhysicsSystem3D.cpp`, `PhysicsWorld3D.cpp`
- `Funke:Funke-Engine/src/Graphics/Renderer3DFrame.cpp` (Lichtsammlung)
- `Funke:Github-Docs/Documentation/Engine-Core/Scenes.md`

**Anweisungen:**

1. Entscheide zwischen zwei Wegen: mehrere Szenen gehören ausdrücklich derselben Simulations- und Renderwelt an, oder gestreamte Chunkdaten werden in eine gemeinsame Spielszene integriert.
2. Setze den gewählten Weg für Physik, Lichter und Schatten um; kläre Besitz und Entladen von Bodies und Lichtern.
3. Beachte die Wechselwirkung mit WLD-005 (Floating Origin).

**Abnahme:**

- [x] Ein Spieler läuft über mehrere Chunkgrenzen: Collider tragen durchgehend, eine globale Sonne beleuchtet alle Chunks, Schatten fallen über Grenzen.
- [x] Nach dem Entladen eines Chunks bleiben keine Bodies, Lichter oder Schattenwerfer zurück.
