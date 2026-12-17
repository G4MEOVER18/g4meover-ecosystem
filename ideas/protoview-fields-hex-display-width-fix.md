# ProtoView — Fields-Modul, Hex-Feld-Anzeigebreite falsch berechnet

## Was

`fields.c::field_to_string()` wandelt einen `ProtoViewField` in seine
Text-Darstellung um, u. a. für Hex-Felder (`FieldTypeHex`). Diese Funktion wird
an zwei Stellen aufgerufen: `view_info.c` (Anzeige der Felder einer bereits
dekodierten Nachricht, z. B. das "Flags"-Feld von `protocols/tpms/renault.c`
und `protocols/tpms/ford.c`) und `view_build.c::render_view_set_fields()` — der
Feld-Editor der "Signal creator"-Ansicht samt zugehöriger Tastatur-Eingabe, der
bislang letzte unüberprüfte Teil von ProtoView laut
`ideas/protoview-digital-signal-tool-app-status.md` (Abschnitt "Fortsetzung").

## Nutzen

Deckt den bislang offenen Rückstellpunkt der ProtoView-Prüfung vollständig ab:
Alle vier nativen Protokoll-Decoder (TPMS-Cluster, KeeLoq, Oregon 2, B4B1)
waren bereits geprüft, der Feld-Editor/Tastatur-Teil der App (`fields.c`,
`view_build.c`) noch nicht. Damit ist jetzt die gesamte ProtoView-Quelle
(16 Dateien, 3701 Zeilen) einmal durchgesehen.

## Betroffene Dateien

- `fields.c` — `field_to_string()`, Fall `FieldTypeHex` (Fund + Fix).
- Wirkt sich aus auf jede Nutzung dieses Falls: `view_info.c` (Zeile 36) und
  `view_build.c` (Zeile 87, Zeile 180 — letztere nur mittelbar, siehe
  "Risiko").

## Fund im Detail

```c
case FieldTypeHex:
    return snprintf(buf, len, "%*llX", (int)(f->len+7)/8, f->uvalue);
```

`f->len` ist laut dem Struct-Kommentar in `app.h` die **Bit**-Breite des
Feldes ("Bits for integers (signed,unsigned,binary,hex)"). Der `%*llX`-Format
erwartet als `*`-Argument die gewünschte **Mindestanzahl Hex-Ziffern**. Eine
Hex-Ziffer deckt 4 Bit ab, also ist die korrekte Formel
`ceil(bits/4)` = `(f->len+3)/4`. Der vorhandene Code rechnet stattdessen
`ceil(bits/8)` = `(f->len+7)/8` — das ist die Anzahl **Bytes**, nicht Hex-
Ziffern, also durchgängig um Faktor 2 zu klein (dieselbe Fehlerklasse
"falsche Einheit/falscher Faktor", die bereits im gesamten TPMS-Cluster,
B4B1 und KeeLoq gefunden wurde, hier aber als Anzeige- statt als
Dekodier-Fehler).

Gegenprobe im selben `switch`: der direkt darüberstehende
`FieldTypeBinary`-Fall verwendet `f->len` unmittelbar ohne Division (ein
Zeichen pro Bit, korrekt) — der Hex-Fall braucht die Division durch 4, nicht
durch 8.

Konkret betroffen sind beide aktuell über `get_fields`/`fieldset_add_hex`
erzeugten bzw. über `fieldset_add_hex` befüllten Hex-Felder:

- `protocols/tpms/renault.c`: "Flags", 6 Bit. Korrekt: 2 Hex-Ziffern
  (`ceil(6/4)`). Vorhandener Code: 1 (`ceil(6/8)`).
- `protocols/tpms/ford.c`: "Flags", 7 Bit. Korrekt: 2 Hex-Ziffern
  (`ceil(7/4)`). Vorhandener Code: 1 (`ceil(7/8)`).

Für jede Bit-Breite > 4 weichen beide Formeln voneinander ab (Host-Repro,
Szenario 4: formelbasierter Sweep über alle Breiten 1..64 Bit, 60 von 64
Breiten betroffen).

## Fix

Minimal-invasiv, eine Zeile, keine Verhaltensänderung an anderer Stelle
(`ideas/protoview-fields-hex-display-width-fix/fields_c.patch`):

```c
-        return snprintf(buf, len, "%*llX", (int)(f->len+7)/8, f->uvalue);
+        return snprintf(buf, len, "%*llX", (int)(f->len+3)/4, f->uvalue);
```

Gegen vier frische, unabhängige Zweitkopien von `antirez/protoview`
(`fd2f6edd43cb813c37a7d912c7dd88f9732d298f`) per `git apply --check`/
`git apply` (drei Kopien) UND per `patch -p1 --dry-run`/`patch -p1` (vierte
Kopie) verifiziert, Ergebnis laut `md5sum` in allen vier Kopien und beiden
Prüfmethoden byte-identisch.

## Host-Repro

`ideas/repro-protoview-fields-hex-display-width-fix/repro.c`: `ProtoViewField`
wörtlich aus `app.h` übernommen, `field_to_string()` zweimal extrahiert
(`field_to_string_ALT()` unverändert/aktuell, `field_to_string_NEU()` mit dem
Fix), nur der für diesen Fund relevante `FieldTypeHex`-Fall (plus der
unveränderte `FieldTypeBinary`-Fall als Kontext). Fünf Szenarien:

1. Renault-Fall (6 Bit, Wert `0x05`): ALT liefert `"5"` (Breite 1), NEU
   liefert `" 5"` (Breite 2) — Werte weichen ab.
2. Ford-Fall (7 Bit, Wert `0x0A`): ALT liefert `"A"`, NEU liefert `" A"`.
3. Voller Wertebereich eines 6-Bit-Feldes (`0x00`..`0x3F`): die tatsächlich
   dargestellten Ziffern (ohne Padding) sind bei ALT und NEU für jeden Wert
   identisch (kein Datenverlust, reine Anzeigebreite), 16 der 64 Werte
   (`0x00`..`0x0F`) zeigen den Breitenunterschied sichtbar.
4. Formelbasierter Sweep über alle Bit-Breiten 1..64: ALT entspricht
   durchgehend `ceil(len/8)`, NEU durchgehend `ceil(len/4)`, beide weichen für
   60 der 64 Breiten (`len` > 4) voneinander ab.
5. Regressions-Hinweis: `field_set_from_string()`/`field_incr_value()` rufen
   `field_to_string()` nicht intern auf und sind von diesem Fix unberührt
   (durch Szenario 3 indirekt bestätigt: identische Ziffern bei ALT/NEU für
   jeden Wert).

Unter `gcc -std=c17 -Wall -Wextra -fsanitize=address,undefined
-fno-sanitize-recover=undefined` bei `-O0`/`-O1`: `262/262 Prüfungen
bestanden`, `ALL CHECKS PASSED`, identischer Output beider
Optimierungsstufen, keine Compiler-Warnungen, keine Sanitizer-Befunde.

## Testhinweis (lokal)

Patch gegen die eigene `antirez/protoview`-Kopie anwenden, `./fbt launch_app
APPSRC=protoview` bauen. Sichtprüfung: in der "Signal creator"-Ansicht den
Renault-Decoder wählen (einer der wenigen mit `get_fields`), zum "Flags"-Feld
navigieren — der angezeigte Wert zwischen den Anführungszeichen sollte vor
dem Fix ohne, nach dem Fix mit einem führenden Leerzeichen (Mindestbreite 2
statt 1) erscheinen, sobald der Wert kleiner als `0x10` ist (z. B. Ausgangswert
`0x1b` zeigt in beiden Fällen zwei Ziffern — Unterschied erst nach Ändern auf
einen Wert < `0x10` sichtbar, z. B. über die `<`-Taste mehrfach dekrementieren).
Regressionsprobe: TPMS-Reader-Funktionstest aus den bereits dokumentierten
TPMS-Vorab-Check-Fixes unverändert durchführbar, da dieser Fix ausschließlich
die Textdarstellung, nie den dekodierten/editierten Wert selbst betrifft.

## Risiko

Rein additiv, eine Zeile, keine Firmware-Änderung, kein neuer Submodul-Pin.
Reine Anzeige-Korrektur ohne Sicherheitsrelevanz: Das Format trägt kein
`0`-Flag, die Mindestbreite füllt ohnehin nur mit Leerzeichen statt führenden
Nullen auf — der Fix macht die Mindestbreite konsistent mit der tatsächlichen
Bit-Breite des Feldes (wie beim direkt benachbarten Binär-Fall), ändert aber
nie die dargestellten Ziffern des Wertes selbst (Host-Repro-Szenario 3). Kein
Einfluss auf `field_set_from_string()`/`field_incr_value()` (Werteingabe/
Inkrement unverändert).

## Offen

Mit diesem Fund ist die ProtoView-Quelle (API-87-Kompatibilität, alle vier
nativen Protokoll-Decoder, jetzt auch `fields.c`/`view_build.c`) vollständig
einmal durchgesehen. `view_build.c` selbst (Ablaufsteuerung des
Feld-Editors) wurde bei dieser Prüfung mitgelesen, ohne einen weiteren
eigenständigen Fund zu ergeben (Dekoder-Auswahl-Schleifen, Inkrement-/
Wraparound-Logik für Signed/Unsigned/Binary/Hex/Bytes und
Tastatur-Callback wurden einzeln gegen die jeweiligen Aufrufer geprüft).

## Quelle

`antirez/protoview`, GitHub, BSD-2-Clause, Commit
`fd2f6edd43cb813c37a7d912c7dd88f9732d298f` (2025-05-05).
