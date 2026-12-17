# Agents

## Modus-Kürzel

Diese Kürzel gelten in allen Chats dieses Projekts. Ein Kürzel am Anfang einer Nachricht oder allein in einer Nachricht setzt den Modus für den ganzen Chat. Ohne ein neues Kürzel bleibt er gültig; `#normal` beendet ihn.

- `#review`: Codereview-Schleife ohne Release. Autonom arbeiten. Nachfragen nur bei größeren oder riskanten Auswirkungen. Gewünschte Änderungen umsetzen, bauen und testen, Code-Review bis keine blockierenden Findings bleiben, Ergebnis berichten. Keine Version erhöhen, kein Commit, kein Push, kein Release.
- `#review-release`: Codereview-Schleife mit Release. Autonom arbeiten. Nachfragen nur bei größeren oder riskanten Auswirkungen. Wie `#review`; wenn keine blockierenden Findings bleiben, das Release durchführen:
  1. Version in `Makefile` (`APP_VERSION`) erhöhen.
  2. Build in GitHub Actions (Workflow `.github/workflows/build.yml`) auf `main` prüfen und Host-Tests ausführen, soweit möglich.
  3. Commit auf `main`, leichten Tag `v<version>` setzen, beides pushen.
  4. CI prüfen (Push-Lauf auf `main` und Tag-Lauf), Release `Nova <version>` samt `Nova.nro` und Release-Text prüfen.
  5. Endstand mit den tatsächlich gesehenen Prüfungen berichten; Verhalten auf Switch-Hardware nicht als geprüft ausgeben.
- `#normal`: Beendet den Modus für den Chat. Es gelten wieder die normalen Regeln: keine automatische Codereview-Schleife und kein automatisches Release; Commit, Push und Release nur auf ausdrückliche Anfrage.
