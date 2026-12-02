# CAN Tools — sanitize_filename() Zeichenbereichs-Fehler (Nebenfund aus der CAN-Tools-Sitzung)

## Was

Bei meiner ersten Durchsicht von **CAN Tools** (`MatthewKuKanich/FlipperCANTools`, App-ID
`can_tools`, siehe `firmware-mining/can-tools-app-port.md`) hatte ich einen Nebenfund in
`cantools_app.c::sanitize_filename()` notiert, aber bewusst nicht im selben Patch mitgelöst
(eigenständiger, kleinerer Folgepunkt). Diesen Rückstellpunkt greife ich hier auf und schließe
ihn vollständig ab.

`sanitize_filename()` wird von `dbc_build_file_path()` (baut den Dateinamen für eine neu
angelegte DBC-Datei aus der Nutzereingabe) und `dbc_sanitize_file_name()` (bereinigt einen
bestehenden Dateinamen beim Umbenennen/Anlegen in "DBC Files") verwendet. Beide Aufrufer
filtern den vom Nutzer eingegebenen Namen auf ein erlaubtes Zeichen-Set; alles außerhalb davon
wird durch `_` ersetzt.

## Fund im Detail

Die Filterbedingung (Zeile 478 der frischen Zweitkopie):

```c
if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'z') || (c >= '0' && c <= '9') ||
   (c == '_')) {
```

Der zweite Vergleich prüft `c <= 'z'` statt des offensichtlich beabsichtigten `c <= 'Z'` — die
erste Teilbedingung (`c >= 'a' && c <= 'z'`) wird dadurch redundant (Kleinbuchstaben sind bereits
vollständig vom zweiten Vergleich mitabgedeckt, da `'A' < 'a' < 'z'` in ASCII gilt), und der
Bereich `'A'..'z'` (0x41–0x7A) deckt zusätzlich zu A–Z und a–z auch die fünf ASCII-Zeichen
zwischen `'Z'` (0x5A) und `'a'` (0x61) ab: `[` `\` `]` `^` `` ` ``. Diese fünf Zeichen laufen
unersetzt durch den Filter, obwohl sie offensichtlich nicht zum beabsichtigten
Zeichenbereich gehören sollen (alles andere außerhalb von A–Z/a–z/0–9/`_` wird korrekt durch
`_` ersetzt).

**Sicherheitswirkung:** keine erkennbare. `.` (für `..`-Traversal) ist bereits nicht im
erlaubten Bereich enthalten und wird weiterhin durch `_` ersetzt; Flipper-Pfade verwenden `/`
statt `\` als Trenner, ein durchgelassenes `\` kann also keinen Verzeichniswechsel auslösen.
Reiner Eingabevalidierungs-Fehler: der Dateiname kann fünf nicht vorgesehene Sonderzeichen
enthalten, die laut Funktionsabsicht herausgefiltert werden sollten.

## Betroffene Dateien

- `can_tools/cantools_app.c`, Funktion `sanitize_filename()` (Zeile 473–487 in der geprüften
  Zweitkopie, Commit-Stand wie in `firmware-mining/can-tools-app-port.md` dokumentiert).

## Fix

Minimal-invasiver, additiver Patch (eine Zeile):

```diff
-        if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'z') || (c >= '0' && c <= '9') ||
+        if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
```

Patch: `firmware-mining/can-tools-sanitize-filename-char-range-fix/cantools_app_c.patch`.

Verifiziert gegen zwei frische, unabhängige Zweitkopien von
`MatthewKuKanich/FlipperCANTools` (Default-Branch, Stand dieser Sitzung) sowohl per
`git apply --check`/`git apply` als auch per `patch -p1 --dry-run`/`patch -p1`; alle vier
Ergebnisse laut `md5sum` byte-identisch zur Arbeitskopie.

## Host-Repro

`firmware-mining/repro-can-tools-sanitize-filename-char-range-fix/repro.c`: die Filterlogik
wortgleich zweimal extrahiert (ALT = Originalstand, NEU = mit Fix), vier Szenarien:

1. Vollständiger Zeichenbereich-Sweep (Byte-Werte 1–255 als Einzelzeichen-Eingabe): bestätigt,
   dass ALT/NEU für genau fünf Zeichen auseinanderlaufen (`[` `\` `]` `^` `` ` ``) — ALT lässt
   sie unverändert durch, NEU ersetzt sie durch `_`; für alle übrigen 250 Byte-Werte liefern
   ALT und NEU identische Ausgaben.
2. Regressionsfall: für alle erlaubten Zeichen (A–Z, a–z, 0–9, `_`) liefern ALT und NEU exakt
   dieselbe, unveränderte Ausgabe — keine Verhaltensänderung im Kernfall.
3. Die fünf konkret betroffenen Zeichen einzeln, mit expliziter Erwartung je Variante.
4. Realistische Eingabe (`vehicle[1]^v2\`old\copy`): ALT lässt den Namen unverändert durch, NEU
   ersetzt alle fünf Sonderzeichen durch `_` (1:1-Substitution, Länge bleibt gleich).

Unter `gcc -std=c17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined`
bei `-O0`/`-O1`: `31/31 Prüfungen bestanden`, `ALL CHECKS PASSED`, identischer Output beider
Optimierungsstufen, keine Compiler-Warnungen, keine Sanitizer-Befunde.

## Testhinweis (lokal)

Patch gegen die eigene `can_tools`-App-Kopie anwenden, mit `ufbt`/`fbt launch_app
APPSRC=can_tools` bauen. Sichtprüfung: in "DBC Maker" einen Dateinamen mit einem der fünf
Zeichen eingeben (z. B. `test[1]`) — vor dem Fix erscheint die Datei unter
`apps_data/can_tools/test[1].dbc`, nach dem Fix unter `apps_data/can_tools/test_1_.dbc`.
Regressionsprobe: ein Dateiname aus nur A–Z/a–z/0–9/`_` (z. B. bereits vorhandene DBC-Dateien
aus der ursprünglichen Fund-Sitzung) muss unverändert zum Stand vor diesem Fix funktionieren.

## Risiko

Sehr gering. Rein additive Verengung eines bereits bestehenden Ersetzungsfilters um fünf
Zeichen, kein Einfluss auf bestehende, bereits korrekt gefilterte Namen (Regressionsfall oben
verifiziert). Keine Änderung an Pfadaufbau, Dateiendung oder sonstiger Logik.

## Offen

Mit diesem Fix ist der zuletzt offene Rückstellpunkt aus der ursprünglichen CAN-Tools-Sitzung
(`firmware-mining/can-tools-app-port.md`) abgeschlossen. Aus demselben CAN-Bus-Cluster bleiben
weiterhin die vier hardwareabhängigen Apps (`can_bus_attack`, `can_commander`,
`can_transceiver`, `canbus`) für künftige Sitzungen offen (externes MCP2515-Transceiver-Modul
nötig) — unverändert aus vorherigen Sitzungen.

## Quelle

`MatthewKuKanich/FlipperCANTools`, Datei `can_tools/cantools_app.c`, Funktion
`sanitize_filename()`. Lizenz laut Repository MIT.
