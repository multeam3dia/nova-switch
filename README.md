# Nova für Nintendo Switch 1 (Homebrew)

Dieses Repository enthält den Homebrew-Port von Nova für die Nintendo Switch 1.
Der Port ist getrennt von der Android-App (`multeam3dia/nova`). Die Android-App
bleibt unverändert.

## Bauen

Das `.nro` wird in GitHub Actions gebaut.
Der Workflow `.github/workflows/build.yml` baut in einem devkitPro-Container
(`devkitpro/devkita64`) mit devkitA64 und libnx. Dazu kommen die
Player-Bibliotheken (mpv mit deko3d, FFmpeg mit Netzwerk und nvtegra, libuam,
deko3d) aus den fertigen Paketen von wiliwili.

- Bei jedem Push auf `main` läuft der Build.
- Bei einem Pull Request läuft der Build.
- Über "Actions" → "Nova bauen" → "Run workflow" startest du ihn von Hand.

Die fertige Datei `Nova.nro` liegt danach beim Lauf unter "Artifacts" als
`nova-nro` zum Herunterladen.

## Auf der Switch starten

1. Homebrew Menu (hbmenu) auf der Switch öffnen.
2. `Nova.nro` auf die SD-Karte nach `/switch/Nova.nro` kopieren.
3. In hbmenu Nova starten. Mit `+` beendest du die App.

Alternativ per WLAN/USB mit `nxlink -s Nova.nro` vom Laptop.

## Stand

Der Port zeigt den Nova-Startbildschirm und hat eine Player-Grundlage auf
Basis von NXMP. Ein Teststream (HLS) und eine eigene URL lassen sich abspielen.

- **A**: auswählen / im Player: Pause
- **D-Pad**: navigieren / im Player links-rechts: 10 Sekunden springen
- **B**: im Player: zurück zum Startbildschirm
- **+**: App beenden

### Eigene URL testen

Lege auf der SD-Karte die Datei `/switch/nova/stream.txt` an:

- Zeile 1: die Stream-URL (HLS `.m3u8` oder MP4)
- Zeile 2 (optional): der Referer

Danach erscheint auf dem Startbildschirm "Eigene URL abspielen".

## Player

Der Player nutzt NXMP als Grundlage: https://github.com/proconsule/nxmp

NXMP ist ein Videoplayer für die Switch auf Basis von mpv mit
deko3d-Rendering und Hardware-Dekodierung (FFmpeg mit nvtegra). Der Renderer
und der ImGui-deko3d-Backend-Code stammen aus NXMP bzw. von mtheall (`ftpd`).
Die mpv- und FFmpeg-Pakete kommen aus den Release-Paketen von wiliwili
(xfangfang, basierend auf Arbeiten von averne).

## Lizenz

Nova für die Switch steht unter GPL-3.0 (siehe `LICENSE`), weil Teile des
Player-Codes aus NXMP (GPL-3.0) stammen.

- NXMP: GPL-3.0, proconsule und darkxex
- mpv / FFmpeg: GPL bzw. LGPL, siehe Pakete
- Dear ImGui: MIT (`third_party/imgui/LICENSE.txt`)
- imgui_nx / imgui_deko3d: MIT, Michael Theall

## Nächste Schritte

1. Netzwerk und HTML-Auswertung der Quellen aus der Android-App nach C/C++
   portieren (libcurl).
2. Katalog, Suche und Detailansicht bauen.
3. Stream-Auflösung (Extractors) mit dem Player verbinden.
4. Bibliothek und Einstellungen auf der SD-Karte speichern.
