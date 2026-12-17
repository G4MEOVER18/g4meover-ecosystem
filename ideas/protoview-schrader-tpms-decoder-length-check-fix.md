# ProtoView — Basis-Schrader-TPMS-Dekoder: Längen-Vorab-Check fehlt der Faktor 2 vollständig und wird am falschen Zeitpunkt ausgewertet

## Was

Fortsetzung der [ProtoView](https://github.com/antirez/protoview)-Prüfung (`antirez/protoview`,
BSD-2-Clause, Commit `fd2f6ed`): letzte noch nicht logikgeprüfte Datei im TPMS-Cluster ist jetzt
`protocols/tpms/schrader.c` (75 Zeilen, Basisvariante — nicht zu verwechseln mit der bereits
behobenen `schrader_eg53ma4.c`, einer anderen Sensorfamilie mit anderer Sync-Sequenz und
anderem Checksummen-Verfahren).

`decode()` enthält einen Längen-Vorab-Check, der zunächst harmloser aussieht als bei den fünf
bereits behobenen Geschwisterdateien:

```c
if (numbits < 64) return false; /* Preamble + data. */

const char *sync_pattern = "1111010101" "01011010";
uint64_t off = bitmap_seek_bits(bits,numbytes,0,numbits,sync_pattern);
if (off == BITMAP_SEEK_NOT_FOUND) return false;

info->start_off = off;
off += 10; /* Skip just the long pulse and the first 3 bits of sync, so
              that we have the first byte of data with the sync nibble
              0011 = 0x3. */

uint8_t raw[8];
uint32_t decoded =
    convert_from_line_code(raw,sizeof(raw),bits,numbytes,off,
        "01","10"); /* Manchester code. */
```

Dieser Check hat dieselben zwei sich verstärkenden Mängel wie Citroen/Ford/Renault/
Schrader-EG53MA4/Toyota — **plus einen dritten, eigenständigen, der diese Datei zur schwächsten
im gesamten TPMS-Cluster macht:**

1. **Falsche Größenordnung.** `64` ist die Anzahl der *dekodierten* Datenbits (8 Bytes, siehe
   `if (decoded < 64) return false;` wenige Zeilen weiter unten), nicht die Anzahl der
   tatsächlich konsumierten *Roh*-Bitmap-Bits. Die Nutzdaten sind Manchester-kodiert
   (`convert_from_line_code(..., "01","10")`), was pro dekodiertem Bit zwei Roh-Bits benötigt —
   der tatsächliche Bedarf ist `8*8*2` (=128), nicht 64.
2. **Falscher Zeitpunkt.** Der Check läuft, *bevor* `bitmap_seek_bits()` die tatsächliche
   Sync-Position überhaupt kennt, und prüft daher nur das *gesamte* `numbits` unter der
   impliziten Annahme, der Sync-Treffer liege bei Offset 0.
3. **Fehlende Sync-Längen-Subtraktion (eigenständig, in keiner der fünf bereits behobenen
   Dateien so vorhanden).** Citroen/Ford/Renault/Schrader-EG53MA4/Toyota subtrahieren im
   Vorab-Check zumindest *etwas* für die Sync-/Präambel-Länge (`numbits-sync_len+8`,
   `numbits-6`, …) — selbst wenn die subtrahierte Konstante im Einzelfall falsch war (Renault)
   oder der Check trotzdem am falschen Zeitpunkt ausgewertet wurde. Hier fehlt diese
   Subtraktion vollständig: `numbits < 64` vergleicht die *gesamte* Aufnahmelänge direkt gegen
   die reine Datenbit-Zahl, ohne jeden Abzug für das 18-Bit-`sync_pattern` oder den
   anschließenden 10-Bit-Skip. Selbst im günstigsten Fall (Sync-Treffer bei Offset 0) wäre der
   tatsächliche Mindestbedarf `10 + 8*8*2` = 138 Rohbits — der Check lässt aber schon ab 64
   Rohbits durch, eine Lücke von 74 Bits, bevor auch nur ein einziges Byte der eigentlichen
   Sync-Position berücksichtigt wird.

**Unabhängige Zweitbestätigung innerhalb derselben Datei:** `info->pulses_count =
(off+8*8*2) - info->start_off;` (Zeile 54) verwendet bereits korrekt den Faktor `8*8*2` für
genau dieselbe Menge Rohbits — derselbe Autoren-Selbstwiderspruch wie bei allen fünf bereits
behobenen Dateien. Damit ist das TPMS-Vorab-Check-Cluster (Citroen/Ford/Renault/
Schrader-EG53MA4/Toyota/Schrader-Basis) jetzt vollständig abgearbeitet.

## Nutzen

Schließt den letzten offenen Punkt im TPMS-Vorab-Check-Cluster ab. Ohne den Fix kann der
Basis-Schrader-TPMS-Decoder ein als "erfolgreich" gemeldetes, Checksummen-korrektes
Fahrzeugreifendruck-/Temperatur-Ergebnis anzeigen, das teilweise aus Speicher jenseits des
tatsächlich empfangenen Funksignals stammt — irreführend für jede Auswertung eines echten
Empfangs. Konkret betroffen wären die beiden angezeigten Messwerte "Pressure kpa" und
"Temperature C" (siehe Host-Repro unten); die Tire-ID bleibt in meinem Testszenario unabhängig
davon echt, da sie in den Bytes vor der Kontamination liegt — das ist aber Zufall der jeweiligen
Abschneide-Position, nicht Eigenschaft des Fixes.

## Betroffene Dateien

- `protocols/tpms/schrader.c` (`antirez/protoview`, Funktion `decode()`) — Fix dieser Sitzung.
- Bereits behoben (vorherige Sitzungen, dieselbe Fehlerfamilie): `protocols/tpms/citroen.c`,
  `protocols/tpms/ford.c`, `protocols/tpms/renault.c`, `protocols/tpms/schrader_eg53ma4.c`,
  `protocols/tpms/toyota.c`. Mit diesem Fix ist das gesamte TPMS-Vorab-Check-Cluster
  abgearbeitet.
- Weiterhin offen, anderer Teil der App: die Bit-Edit-/Keyboard-Ansicht von ProtoView selbst.

## Fund im Detail

`decode_signal()` in `signal.c` reicht an jeden Decoder denselben per bloßem `malloc()` (ohne
`memset`) angelegten, fest 4096 Byte großen Scratch-Puffer durch (bereits im KeeLoq-, Citroen-,
Ford-, Renault-, Schrader-EG53MA4- und Toyota-Fund dokumentiert). `bitmap_get()`/
`bitmap_match_bits()`/`convert_from_line_code()` sind dabei an `numbytes` (die Byte-*Kapazität*
dieses Puffers) gebunden, nicht an `numbits` (die Anzahl tatsächlich abgetasteter Bits) — lesen
also klaglos über das Ende des echten Empfangs hinaus, falls der aufrufende Decoder das nicht
selbst verhindert. Der nachgelagerte Check `if (decoded < 64) return false;` schützt davor
nicht: `decoded` zählt nur, wie viele Bits `convert_from_line_code()` erfolgreich als "01"/"10"
erkannt hat, unabhängig davon, ob diese Bits aus dem echten Empfang oder aus dem
Scratch-Speicherrest stammen.

Konkretes Szenario: eine Aufnahme mit `numbits=90` (Sync-Treffer bei Offset 0, 18 Sync-Bits, 10
davon beim Skip verbraucht, plus 80 reale Nutzdaten-Rohbits, das entspricht 5 der 8 Bytes). Der
bestehende Check prüft `90 < 64` → `false`, lässt die Dekodierung also durch, obwohl nach dem
Sync-Skip (`off=10`) nur `80` statt der tatsächlich benötigten `128` Rohbits real abgetastet
wurden. `convert_from_line_code()` liest klaglos über `numbits` hinaus weiter und komplettiert
die fehlenden 3 Bytes aus dem Scratch-Puffer-Rest — der dort zufällig vorhandene Inhalt wird
unverändert als "Pressure kpa"/"Temperature C" angezeigt, inklusive eines dafür nötigen,
zufällig passenden CRC8-Bytes aus derselben Quelle.

Zwei weitere Varianten zeigen, dass selbst ein naiver Fix, der nur die Größenordnung korrigiert
(`numbits < 8*8*2` statt `numbits < 64`), für diese Datei **allein zweimal** nicht ausreicht:

- **Zeitpunkt (wie bei allen fünf bereits behobenen Dateien):** bei einem Sync-Treffer erst bei
  Offset 250 (insgesamt ausreichend langem `numbits=340`) prüft eine reine Größen-Korrektur
  weiterhin nur die Gesamtlänge, nicht die nach der tatsächlichen Trefferposition verbleibenden
  Bits, und lässt die Kontamination ebenfalls durch.
- **Fehlende Sync-Längen-Subtraktion (eigenständig, nur in dieser Datei so beobachtet):** selbst
  bei Sync-Treffer Offset 0 reicht die reine Größen-Korrektur nicht aus, wenn `numbits` exakt
  `128` beträgt — `128 < 128` ist falsch, der Check lässt also durch, obwohl nach dem
  10-Bit-Skip nur `118` statt der benötigten `128` Rohbits folgen. Diese Lücke existiert bei
  keiner der fünf bereits behobenen Dateien in dieser Form, weil sie alle zumindest einen
  (teilweise fehlerhaften) Sync-Längen-Abzug im Vorab-Check hatten.

## Fix

Minimal-invasiv, eine Einzelstelle in `protocols/tpms/schrader.c`, keine Änderung der
Bit-Extraktions- oder Signal-Erkennungslogik: nach `off += 10; /* Skip just the long pulse and
the first 3 bits of sync, ... */` (nachdem die tatsächliche Trefferposition bekannt ist) eine
neue Prüfung einfügen: `if (off + 8*8*2 > numbits) return false;` — korrekte Rohbit-Größenordnung
(128 statt 64), ausgewertet an der echten Sync-Position plus Skip statt vorab unter der Annahme
Offset 0 und ohne jeden Sync-Längen-Abzug. Der bestehende Vorab-Check (Zeile 26) bleibt
unverändert als billiger Schnellausschluss vor der Sync-Suche erhalten — er ist jetzt
redundant-aber-harmlos, nicht mehr die einzige Absicherung.

Patch in `ideas/protoview-schrader-tpms-decoder-length-check-fix/schrader_c.patch`. Gegen drei
frische, unabhängige Zweitkopien von `antirez/protoview`
(`fd2f6edd43cb813c37a7d912c7dd88f9732d298f`) per `git apply --check`/`git apply` UND separat per
`patch -p1 --dry-run`/`patch -p1` verifiziert, Ergebnisdatei in allen drei Kopien laut `md5sum`
byte-identisch.

## Host-Repro

`ideas/repro-protoview-schrader-tpms-decoder-length-check-fix/repro.c`: alle von `decode()`
genutzten Bitmap-Primitiven (`bitmap_get`/`bitmap_set`/`bitmap_match_bits`/`bitmap_seek_bits`/
`convert_from_line_code`) und `crc8()` wörtlich aus `signal.c`/`crc.c` übernommen, `decode()`s
Kernlogik in drei Varianten transkribiert: ALT (Original, fehlerhaft), MID (nur Größenordnung
korrigiert, weiterhin vor der Sync-Suche und ohne Sync-Längen-Abzug ausgewertet) und NEU
(tatsächlicher Fix: nach der Sync-Suche plus Skip, mit korrekter Größenordnung). Fünf Szenarien:

- **Szenario 1** (Sync-Treffer bei Offset 0, nur 5 von 8 Bytes real abgetastet, Rest aus
  Scratch-Speicher mit einem eindeutig fremden `0xDE`/`0xAD`-Markerpaar plus passend berechnetem
  CRC8-Byte): ALT meldet fälschlich einen vollständigen, CRC8-korrekten Erfolg, `raw[5]`/`raw[6]`
  sind exakt der Marker (Beweis: diese Bytes stammen nicht aus dem echten Signal), während
  `raw[1..4]` (Tire ID) unverändert aus der echten Nachricht stammen. MID und NEU lehnen hier
  beide korrekt ab — bei Offset 0 reicht eine reine Größen-Korrektur allein hier bereits aus.
- **Szenario 1b** (isoliert den dritten, eigenständigen Mangel: identischer Offset-0-Fall, aber
  `numbits` exakt auf MID's bloßer Schwelle von 128 statt genügend für den 10-Bit-Skip danach):
  MID akzeptiert fälschlich trotz Größen-Korrektur, weil es den Sync-Längen-Abzug komplett
  auslässt; nur NEU lehnt korrekt ab (`off(10)+128=138 > numbits(128)`).
- **Szenario 2** (identischer 5-von-8-Bytes-Schnitt, aber Sync-Treffer erst bei Offset 250, bei
  insgesamt ausreichend langem `numbits`): ALT und **MID** melden beide fälschlich Erfolg mit
  demselben Marker in `raw[5]`/`raw[6]` — Beleg, dass eine reine Größen-Korrektur ohne
  Verschiebung des Checks hinter die Sync-Suche nicht ausreicht. Nur NEU lehnt korrekt ab.
- **Szenario 3** (vollständige, echte Aufnahme ohne jede Kontamination): ALT, MID und NEU
  dekodieren alle identisch und korrekt — Regressionsprobe, der Fix verändert das Verhalten für
  echte, vollständige Signale nicht.
- **Szenario 4** (grob zu kurze Aufnahme, nicht einmal das 18-Bit-Sync-Muster passt hinein): alle
  drei Varianten lehnen korrekt ab.

Unter `gcc -std=c17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined`
bei `-O0`/`-O1`: `23/23 Prüfungen bestanden`, `ALL CHECKS PASSED`, identischer Output beider
Optimierungsstufen, keine Compiler-Warnungen, keine Sanitizer-Befunde.

## Testhinweis (lokal)

Patch gegen die eigene `antirez/protoview`-Kopie anwenden (zusätzlich zu den bereits
dokumentierten `furi_hal_subghz_load_preset()`-, B4B1-, KeeLoq-, Citroen-, Ford-, Renault-,
Schrader-EG53MA4- und Toyota-Fixes), dann `./fbt launch_app APPSRC=protoview` innerhalb des
eigenen `G4MEOVER-FW`-Baums bauen. Funktionstest: eigenen Basis-Schrader-TPMS-Reifendrucksensor
(443,92 MHz OOK, 120µs Pulslänge, z. B. in bestimmten FIAT-Chrysler-/Mercedes-Fahrzeugen
verbaut) empfangen, "Tire ID"/"Pressure kpa"/"Temperature C" müssen über mehrere Empfänge
desselben Sensors hinweg konstant und plausibel bleiben. Regressionsprobe: ein vollständig und
störungsfrei empfangenes Signal muss vor und nach dem Fix identisch dekodiert werden (siehe
Host-Repro-Szenario 3) — der Fix darf ausschließlich unvollständige/kontaminierte Aufnahmen
zusätzlich ablehnen, keine vorher funktionierenden Fälle.

## Risiko

Rein additiv (eine neue Prüfung), keine Änderung der Bit-Extraktions- oder
Signal-Erkennungslogik, kein neuer Sende-Pfad. Reine Empfangs-/Anzeigefunktion für fremde
TPMS-Sensordaten (Reifendruck/Temperatur), kein Eingriff in Ziel-Hardware — fällt wie der Rest
von ProtoView unter reine passive Signalanalyse.

## Offen

Mit diesem Fix ist das gesamte TPMS-Vorab-Check-Cluster (Citroen/Ford/Renault/
Schrader-EG53MA4/Toyota/Schrader-Basis) abgearbeitet. Weiterhin offen: die Bit-Edit-/
Keyboard-Ansicht von ProtoView selbst (anderer Teil der App, nicht Teil des TPMS-/
Protokoll-Decoder-Vorab-Check-Musters).

## Quelle

`antirez/protoview`, GitHub, BSD-2-Clause, Commit `fd2f6edd43cb813c37a7d912c7dd88f9732d298f`
(2025-05-05), Datei `protocols/tpms/schrader.c`.
