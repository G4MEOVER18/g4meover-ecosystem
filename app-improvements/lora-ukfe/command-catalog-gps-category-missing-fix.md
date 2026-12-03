# lora-ukfe — GPS-Kategorie (0x4x) in command_catalog.h fehlt komplett: zwei Befehle permanent unerreichbar

## Was
Beim Gegenlesen von `rf/ukfe_rf.h` fuer den zuletzt (siehe
`rf-protocol-doc-commands-table-ble-missing-fix.md`) abgeschlossenen
Bluetooth/BLE-Nachzug ist mir die naechste, dort als Rueckstellpunkt vermerkte
Kategorie aufgefallen: die GPS-Kategorie (0x4x).

```c
// -- GPS (0x4x) --
UkfeRfCmdGpsStatus   = 0x40,
UkfeRfCmdGpsWardrive = 0x41,
```

Anders als beim BLE-Fund (dort waren die Befehle bereits ueber das Menue
erreichbar, nur die Doku fehlte) habe ich hier per `grep -rn
"GpsStatus\|GpsWardrive\|UkfeRfCmdGps"` ueber den gesamten Baum geprueft: beide
Symbole tauchen **ausschliesslich** in `rf/ukfe_rf.h` auf. Kein Eintrag in
`command_catalog.h` (kein `FN_GPS[]`-Array, keine `CATALOG[]`-Zeile), keine
Referenz in `uart_comm.c` oder einer Scene. Das Menue baut sich in
`scenes/scene_menu.c` ausschliesslich generisch aus `CATALOG[]` auf
(`build_menu()` iteriert `CATALOG[s_cat].fns[]`, `menu_callback()` ruft
`send_fn()` mit dem per Index gefundenen Eintrag) — ein Cmd-Wert, der in
keinem `UkfeFn[]`-Array steht, ist vom Flipper aus schlicht nicht ausloesbar,
unabhaengig davon, ob die Gegenseite (Hub/Satellit) ihn irgendwann einmal
behandeln wuerde. Beide Befehle sind damit toter Code: definiert, aber seit
Einfuehrung nie verdrahtet.

Fuer die Menue-Beschriftung habe ich bewusst die im Katalog bereits etablierte
`[Roadmap]`-Konvention uebernommen (siehe `FN_SUBGHZ[]`: "sendet, Executor
folgt") statt ein Geraete-Tag (`[V4]`/`[V3]`/`[V4+V3]`) zu erraten — anders als
bei WiFi/BLE/Drohnen-Befehlen gibt es fuer die GPS-Kategorie keine
Dokumentation oder Code-Referenz, die festlegt, welches Geraet die GPS-Hardware
physisch trägt. `[Roadmap]` trifft den tatsaechlichen Stand praezise: Protokoll-
Slot und Wire-Format-Platz existieren, ein Executor ist noch offen.

## Nutzen
- Die beiden GPS-Befehle werden erstmals vom Flipper-Menue aus ausloesbar,
  sobald irgendeine Gegenstelle sie behandelt — ohne diesen Fix bliebe die
  gesamte 0x4x-Kategorie permanent totes Protokoll, egal was auf der
  Hub-/Satelliten-Seite implementiert wird.
- Rein additiv: eine neue Kategorie zwischen "Drohnen/RID" und "LoRaWAN/TTN"
  eingefuegt, keine bestehende `UkfeFn[]`- oder `CATALOG[]`-Zeile veraendert
  oder verschoben (ausser dem Nachruecken der danach folgenden Indizes, was der
  generische Durchlauf per `CATALOG_COUNT`/`sizeof()` bereits korrekt
  handhabt — siehe Host-Repro, Regressions-Check).
- Macht den naechsten Schritt (GPS-Executor auf Hub/Satellit) unabhaengig
  planbar: die Flipper-Seite blockiert dann nicht mehr auf einer fehlenden
  Katalog-Zeile.

## Betroffene Dateien
- `command_catalog.h` — neues `static const UkfeFn FN_GPS[]`-Array
  (`UkfeRfCmdGpsStatus`, `UkfeRfCmdGpsWardrive`, beide ohne Argument) sowie
  eine zusaetzliche `UKFE_CAT("GPS", FN_GPS)`-Zeile in `CATALOG[]`, eingefuegt
  nach `"Drohnen/RID"` und vor `"LoRaWAN/TTN"`.

Keine Aenderung an `rf/ukfe_rf.h` (Enum bereits korrekt), `scenes/scene_menu.c`
(generischer Durchlauf braucht keine Anpassung, siehe Host-Repro) oder
`uart_comm.c` (keine RX-Antwort fuer diese beiden Cmds betroffen).

## Patch
`command-catalog-gps-category-missing-fix/command_catalog.patch` — gegen zwei
frische, unabhaengige Kopien von `G4MEOVER18/lora-ukfe` (`main`, `7a03e343`)
sowohl mit `git apply --check`/`git apply` als auch mit `patch -p1
--dry-run`/`patch -p1` verifiziert; `md5sum` der gepatchten
`command_catalog.h` in beiden Kopien identisch (`ac1272ce785f6cdd6661a4cace8baa50`).

```diff
+// -- GPS (0x4x) — Roadmap: Cmd + Rahmen existieren in rf/ukfe_rf.h, Executor folgt --
+static const UkfeFn FN_GPS[] = {
+    {"GPS-Status [Roadmap]",          UkfeRfCmdGpsStatus,   0, false},
+    {"GPS-Wardrive (ohne WiFi) [Roadmap]", UkfeRfCmdGpsWardrive, 0, false},
+};
+
 // -- LoRaWAN / TTN (Weitverkehr) — 0x60 joint V4 SELBST + spiegelt an V3 (beide -> TTN, SF9) --
 static const UkfeFn FN_LORAWAN[] = {
     {"TTN Join+Uplink [V4+V3]", UkfeRfCmdLoraJoin, 0, false},
 };
...
     UKFE_CAT("Drohnen/RID",  FN_DRONE),
+    UKFE_CAT("GPS",          FN_GPS),
     UKFE_CAT("LoRaWAN/TTN",  FN_LORAWAN),
```

Vollstaendiger Diff in der Patch-Datei. Kein neuer Include, keine
Typ-/Signaturaenderung — nur ein zusaetzliches Array plus eine zusaetzliche
Tabellenzeile.

## Host-Repro
Reine Datentabellen-/Iterationslogik (kein UART-, GUI- oder Storage-Zugriff).
Der generische Katalog-Durchlauf aus `scene_menu.c` (`build_menu()`/
`menu_callback()`) ist als `catalog_find()` nachgebaut und sucht ein `cmd`-Byte
ueber alle Kategorien/Funktionen hinweg — das entspricht exakt dem, was das
Flipper-Menue dem Nutzer ueberhaupt anbieten kann:

```
$ gcc -std=c11 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -O0 -o repro repro.c && ./repro
BUG:  GpsStatus (0x40)   im ALT-Katalog gefunden=nein (erwartet: nein -- unerreichbar)
BUG:  GpsWardrive (0x41) im ALT-Katalog gefunden=nein (erwartet: nein -- unerreichbar)
FIX:  GpsStatus (0x40)   im NEU-Katalog gefunden=ja, name="GPS-Status [Roadmap]", cmd=0x40, has_arg=0
FIX:  GpsWardrive (0x41) im NEU-Katalog gefunden=ja, name="GPS-Wardrive (ohne WiFi) [Roadmap]", cmd=0x41, has_arg=0
OK:   alle 4 Bestands-Kategorien (Name/count/Eintraege) unveraendert, nur 1 neue Kategorie "GPS" an Index 3 eingefuegt (NEW_CATALOG_COUNT=5)
Alle Szenarien bestaetigt (exit code 0)
```

Fuenf Szenarien: (1)+(2) beide GPS-Cmds sind im ALT-Katalog in keiner
Kategorie auffindbar (Beleg fuer den Bug); (3)+(4) beide sind im NEU-Katalog
auffindbar, mit korrektem `cmd`-Byte und `has_arg=false`; (5) Regressions-
Check per `memcmp()` — alle vier nachgebildeten Bestands-Kategorien
(WiFi/Bluetooth/Drohnen-RID/LoRaWAN-TTN) bleiben inhaltlich byte-identisch,
nur die neue GPS-Kategorie kommt als fuenfter Eintrag hinzu, `CATALOG_COUNT`
waechst korrekt um genau 1. Bei `-O0` und `-O1` identischer Output, keine
Compiler-Warnungen, keine Sanitizer-Befunde — in
`repro-command-catalog-gps-category-missing-fix/repro.c`.

Funktionaler Test danach lokal auf dem Flipper: patchen, mit `ufbt`/`fbt`
bauen und flashen, im Menue "GPS" als neue Kategorie zwischen "Drohnen/RID"
und "LoRaWAN/TTN" sehen, beide Eintraege ausloesen und per UART-Sniff
bestaetigen, dass `cmd=0x40` bzw. `cmd=0x41` ohne Argument-Bytes gesendet
wird (kein Hub-/Satelliten-Executor noetig fuer diesen Teiltest — es geht nur
um die TX-Seite).

## Risiko
- Sehr niedrig: ein zusaetzliches `static const`-Array plus eine zusaetzliche
  Tabellenzeile. Kein bestehender Cmd-Wert, kein bestehendes Array und keine
  bestehende `CATALOG[]`-Zeile veraendert. `CATALOG_COUNT` und alle
  `CATALOG[i].count`-Werte werden weiterhin per `sizeof()` berechnet, kein
  hartkodierter Index irgendwo im Baum (siehe `grep`-Befund in der
  Begruendung) — keine Folgeaenderung an `scene_menu.c` noetig.
- Menue-Label (`[Roadmap]`) und Platzierung (zwischen "Drohnen/RID" und
  "LoRaWAN/TTN") sind meine Einordnung anhand der im Katalog bereits
  etablierten Konventionen, nicht aus einer Quelle im Baum uebernommen — bei
  Bedarf lokal leicht anzupassen (siehe Patch, reine Textaenderung).
- Kein Sicherheits-/Missbrauchsrisiko: reine Menue-Erreichbarkeit, keine neue
  Funk-, Authentifizierungs- oder Speicheraenderung. Ob/wie ein Hub oder
  Satellit `GpsStatus`/`GpsWardrive` tatsaechlich beantwortet, bleibt
  vollstaendig offen und unabhaengig von diesem Fix.

## Testhinweis
Siehe Host-Repro oben (vollstaendig ohne Hardware verifizierbar). Fuer den
vollen funktionalen Test lokal patchen, mit `ufbt`/`fbt` bauen und flashen,
dann wie oben beschrieben die neue "GPS"-Kategorie im Menue pruefen und die
gesendeten Frames per UART-Sniff gegen `cmd=0x40`/`0x41`, `arg_len=0`
abgleichen.

## Quelle
- `G4MEOVER18/lora-ukfe` (main, `7a03e343`): `rf/ukfe_rf.h` (`UkfeRfCmd`-Enum,
  GPS-Kategorie-Kommentar), `command_catalog.h` (vollstaendiger Katalog,
  Beleg fuer die fehlende Kategorie sowie Vorbild fuer die `[Roadmap]`-
  Konvention aus `FN_SUBGHZ[]`), `scenes/scene_menu.c` (generischer
  `CATALOG[]`-Durchlauf, Beleg dass kein Sonderfall pro Kategorie noetig ist),
  eigener vorheriger Fund `rf-protocol-doc-commands-table-ble-missing-fix.md`
  (Ausgangspunkt: dort als naechster Rueckstellpunkt vermerkt).

## Offen (bewusst nicht mitbehoben)
- `rf/RF_PROTOCOL.md` §3 dokumentiert die GPS-Kategorie bewusst noch nicht:
  anders als beim BLE-Fund waere das aktuell irrefuehrend, da die Befehle vor
  diesem Patch gar nicht sendbar sind. Sobald dieser Patch lokal uebernommen
  ist, gehoert die GPS-Zeile analog zum BLE-Nachzug in §3 ergaenzt — als
  eigener, naechster Teilschritt zurueckgestellt, um Code- und
  Doku-Aenderung hier nicht zu vermischen.
- Unveraendert: `RF_PROTOCOL.md` §3 bleibt auch fuer USB/HID (0x5x), LoRaWAN
  (0x60), Remote-ID (0x2B) sowie Nachzuegler in den bereits dokumentierten
  Kategorien unvollstaendig — jede Kategorie weiterhin als eigener,
  kuenftiger Teilschritt zurueckgestellt.
- Welches Geraet (V4-Hub, V3-Satellit oder beide) die physische GPS-Hardware
  trägt und damit `GpsStatus`/`GpsWardrive` tatsaechlich beantworten koennte,
  ist im gesamten Baum nirgends festgelegt (siehe Begruendung oben) — eine
  spaetere Einordnung ins Geraete-Tag-Schema (`[V4]`/`[V3]`/`[V4+V3]`) statt
  `[Roadmap]` braucht diese Entscheidung zuerst.
- Der eigentliche Executor fuer beide Befehle (Hub- oder Satelliten-seitige
  Behandlung von `UkfeRfCmdGpsStatus`/`UkfeRfCmdGpsWardrive`) ist nicht
  Gegenstand dieses Fixes — reine Flipper-seitige Erreichbarkeit.
