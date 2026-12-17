# Nova für Nintendo Switch 1 (Homebrew)

Dieses Repository enthält den Homebrew-Port von Nova für die Nintendo Switch 1.
Der Port ist getrennt von der Android-App (`multeam3dia/nova`). Die Android-App
bleibt unverändert.

## Bauen

Das `.nro` wird in GitHub Actions gebaut.
Der Workflow `.github/workflows/build.yml` baut in einem devkitPro-Container
(`devkitpro/devkita64`) mit devkitA64 und libnx.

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

Aktuell ist der Port nur ein Startbildschirm. Er zeigt Name und Version und
beendet sich mit `+`. Das prüft die Werkzeugkette und den Build in GitHub.

## Player

Für den Player soll NXMP als Grundlage dienen:
https://github.com/proconsule/nxmp

NXMP ist ein Videoplayer für die Switch auf Basis von mpv. Er nutzt mpv mit
deko3d-Rendering und Hardware-Dekodierung (FFmpeg mit nvtegra). NXMP steht
unter GPL-3.0.

Geplante Schritte:

1. Startbildschirm bauen (dieser Stand).
2. Player-Grundlage mit mpv/deko3d einbauen (NXMP).
3. Quellen, Katalog und Suche aus der Android-App in C/C++ nachbauen.
4. Stream-Auflösung und Player verbinden.
5. Bibliothek und Einstellungen auf der SD-Karte speichern.
