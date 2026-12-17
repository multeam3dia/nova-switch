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

## Funktionen

Der Port bringt die echte Nova-Oberfläche mit:

- **Katalog**: Filme, Serien und Anime. Bereiche "Beliebt" (mit den
  Gruppen der Seite und "Mehr laden"), "A–Z" (Buchstabenleiste, bei Filmen
  aus dem Titelkatalog geschnitten), "Genre" und "Suche".
- **Suche**: Texteingabe über die Switch-Bildschirmtastatur, Treffer nach
  Relevanz sortiert (wie in der Android-App).
- **Details**: Poster, Titel, Jahr, Altersfreigabe bzw. Laufzeit, Genres,
  Beschreibung, Staffel-Auswahl in der Nova-Reihenfolge und Episodenliste.
- **Hoster**: Hoster einer Episode oder eines Films, gruppiert nach Sprache.
- **Wiedergabe**: HLS- und MP4-Streams über mpv (Hardware-Dekodierung) mit
  Pause, 10-Sekunden-Sprüngen und Fortschrittsanzeige.
- **Fehler**: kurze deutsche Meldungen, "Nochmal versuchen" mit `A`.
- **Update**: prüft beim Start GitHub auf ein neues Release. Gibt es eine neue
  Version, zeigt Nova die Änderungen und lädt `Nova.nro` mit Fortschrittsanzeige
  nach `/switch/Nova.nro` (bzw. an den Pfad der laufenden NRO). Danach Nova mit
  `+` beenden und neu starten. Mit `-` öffnest du den Update-Bildschirm erneut.

Hinweis: Aniworld und Filmo spielen Streams direkt ab. Serienstream verlangt
seit einer Umstellung auf der Webseite ein Captcha (Turnstile/ALTCHA), bevor
es den Hoster freigibt. Katalog, Details und Hoster-Liste gehen dort, die
Wiedergabe meldet "SerienStream verlangt ein Captcha".

### Steuerung

- **A**: auswählen / öffnen / im Player: Pause / im Fehlerfall: nochmal
- **D-Pad / Stick**: navigieren / im Player links-rechts: 10 Sekunden springen
- **B**: zurück (im Player: zurück zur Hoster-Liste)
- **-**: Update-Bildschirm öffnen (wenn ein Update verfügbar ist)
- **+**: App beenden

Noch nicht eingebaut: Bibliothek/Favoriten, Weiterschauen und Einstellungen.
Die App speichert derzeit nichts auf der SD-Karte.

## Technik

- Netzwerk: eigener HTTP/HTTPS-Client mit mbedTLS (devkitPro-curl hat kein
  TLS). Das CA-Bundle liegt in `romfs/cacert.pem`. Falls die
  Zertifikatsprüfung scheitert (z. B. falsche Uhrzeit), wird die Verbindung
  wie beim Player ohne Prüfung aufgebaut.
- HTML: Gumbo-Parser (`third_party/gumbo-parser`) mit eigenen DOM-Helfern;
  die Quellen (Aniworld, Serienstream, Filmo), Karten-/Staffel-Logik und die
  Extraktoren (VOE, Filemoon & Co.) sind aus der Android-App nach C++ portiert.
- Poster: werden im Hintergrund geladen, im Main-Thread dekodiert (stb_image)
  und als deko3d-Texturen gehalten.
- Player: NXMP als Grundlage: https://github.com/proconsule/nxmp
  Renderer und ImGui-deko3d-Backend stammen aus NXMP bzw. von mtheall
  (`ftpd`). Die mpv- und FFmpeg-Pakete kommen aus den Release-Paketen von
  wiliwili (xfangfang, basierend auf Arbeiten von averne).

## Lizenz

Nova für die Switch steht unter GPL-3.0 (siehe `LICENSE`), weil Teile des
Player-Codes aus NXMP (GPL-3.0) stammen.

- NXMP: GPL-3.0, proconsule und darkxex
- mpv / FFmpeg: GPL bzw. LGPL, siehe Pakete
- Dear ImGui: MIT (`third_party/imgui/LICENSE.txt`)
- imgui_nx / imgui_deko3d: MIT, Michael Theall
- Gumbo: Apache-2.0 (`third_party/gumbo-parser/COPYING`)
- stb_image: MIT / Public Domain (`source/stb_image.h`)
- CA-Bundle: Mozilla Public License 2.0 (`romfs/cacert.pem`)
