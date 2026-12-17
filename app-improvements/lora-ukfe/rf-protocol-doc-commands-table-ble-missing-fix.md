# lora-ukfe — RF_PROTOCOL.md §3 listet die komplette Bluetooth/BLE-Kategorie (0x3x) nicht auf

## Was
Ich habe den unter "Offen" mehrfach zurückgestellten größeren Rückstellpunkt
("§3 Commands-Tabelle deutlich unvollständiger als §4, Kategorie für
Kategorie abzuarbeiten") aufgegriffen und als ersten Teilschritt genau eine
Kategorie behoben: die Bluetooth/BLE-Befehle. `rf/RF_PROTOCOL.md` §3
("Commands (Flipper → Heltec)") endet bei BEACON_SPAM (0x24) — die komplette
BLE-Kategorie fehlt, obwohl `rf/ukfe_rf.h` seit Einführung des
Binärprotokolls vier BLE-Befehle kennt:

```c
UkfeRfCmdBleScan     = 0x30,
UkfeRfCmdBleSpam     = 0x31,  // args: uint8 mode (Apple/Android/Samsung/Windows)
UkfeRfCmdSourApple   = 0x32,
UkfeRfCmdBleSniff    = 0x33,
```

Per `grep -rn "0x30\|0x31\|0x32\|0x33\|UkfeRfCmdBle\|UkfeRfCmdSourApple"` über
den gesamten Baum bestätigt: dieselben vier Werte tauchen auch in
`command_catalog.h` auf (Kategorie `FN_BLE[]`, Menüeinträge "BLE-Scan",
"Spam Apple/Android/Samsung/Windows" — alle vier über denselben
`UkfeRfCmdBleSpam` mit `arg` 0–3 —, "Sour Apple", "BLE-Sniff") und werden in
`scenes/scene_menu.c::send_fn()` 1:1 nach dem in `ukfe_rf.h` dokumentierten
Argument-Schema in den Frame gepackt (1 Arg-Byte nur, wenn `has_arg` gesetzt
ist). `json_parse.c` kennt keinen der vier Befehle — anders als bei
`UkfeRfRespRelayed` gibt es hier kein Vorbild aus der toten JSON-Ära, die
Spalte "entspricht altem JSON" ist für alle vier Zeilen daher `–`. Reine
Dokumentationslücke, kein Code-Fund: Firmware und Katalog verhalten sich
unverändert, nur die Referenztabelle war unvollständig.

## Nutzen
- Wer `RF_PROTOCOL.md` als alleinige Protokollreferenz für eine
  Heltec/Satelliten-Neuimplementierung heranzieht, sieht jetzt auch die
  BLE-Kategorie mit korrektem Wert, Argumentbreite und den vier
  `BLE_SPAM`-Modi — vorher fehlte eine ganze, bereits produktiv über den
  Katalog erreichbare Befehlsgruppe komplett aus der Dokumentation.
- Rein additiv: vier Tabellenzeilen byte-sortiert direkt nach BEACON_SPAM
  (0x24) angehängt (0x30 ist der nächsthöhere dokumentierte Wert), keine
  bestehende Zeile verändert.
- Kleinster sinnvoll abgeschlossener Schritt aus dem größeren
  Rückstellpunkt: nur die BLE-Kategorie, nicht GPS/USB-HID/LoRaWAN/
  Remote-ID — die bleiben bewusst für künftige Sitzungen offen (siehe
  "Offen").

## Betroffene Dateien
- `rf/RF_PROTOCOL.md` — §3, Commands-Tabelle: vier Zeilen ergänzt. Keine
  andere Zeile, kein anderer Abschnitt verändert. Keine Code-Datei
  betroffen.

## Patch
`rf-protocol-doc-commands-table-ble-missing-fix/RF_PROTOCOL.patch` — gegen
zwei frische, unabhängige Kopien von `G4MEOVER18/lora-ukfe` (`main`,
`7a03e343`) sowohl mit `git apply --check`/`git apply` als auch mit
`patch -p1 --dry-run`/`patch -p1` verifiziert; `md5sum` der gepatchten
`rf/RF_PROTOCOL.md` in beiden Kopien identisch
(`16fb01285b4b6fd63ae8d4c2f9aef67c`). Andere Tabellenzeilen als der bereits
vorhandene `rf-protocol-doc-relayed-missing-fix`-Patch (§4 statt §3) und
unabhängig von den beiden noch nicht lokal übernommenen
`uart_comm.c`-Patches — kein Überschneidungsrisiko.

```diff
 | BEACON_SPAM | 0x24 | mode 1B | `{"cmd":"wifi_beacon_spam"}` |
+| BLE_SCAN | 0x30 | – | – |
+| BLE_SPAM | 0x31 | mode 1B (0=Apple,1=Android,2=Samsung,3=Windows) | – |
+| SOUR_APPLE | 0x32 | – | – |
+| BLE_SNIFF | 0x33 | – | – |
```

## Risiko
- Keins: reine Markdown-Tabellenergänzung in einer Referenzdokumentation,
  keine Code-, Protokoll- oder Verhaltensänderung auf Flipper- oder
  Heltec-Seite. Kein Build-, Flash- oder Funktionstest nötig — die vier
  neuen Zeilen sind Wert für Wert aus `rf/ukfe_rf.h` und `command_catalog.h`
  übernommen.

## Testhinweis
Vollständig ohne Hardware und ohne Build überprüfbar: die vier neuen
Tabellenzeilen gegen `rf/ukfe_rf.h` (`UkfeRfCmdBleScan`/`BleSpam`/
`SourApple`/`BleSniff`, Werte 0x30–0x33, Kommentar zum `mode`-Argument bei
`BleSpam`) und gegen `command_catalog.h` (`FN_BLE[]`, `arg`/`has_arg` pro
Menüeintrag) gegenlesen — Wert, Argumentbreite und Modi-Zuordnung müssen
übereinstimmen. Lokal: Patch anwenden, `git diff`/Markdown-Vorschau der
Tabelle gegenlesen, committen.

## Quelle
- `G4MEOVER18/lora-ukfe` (main, `7a03e343`): `rf/RF_PROTOCOL.md` (§3,
  Commands-Tabelle), `rf/ukfe_rf.h` (`UkfeRfCmd`-Enum, BLE-Werte 0x30–0x33),
  `command_catalog.h` (`FN_BLE[]`), `scenes/scene_menu.c` (`send_fn()`,
  Argument-Packing), `json_parse.c` (zur Bestätigung: kein JSON-Vorbild für
  BLE-Befehle). Eigener vorheriger Fund `rf-protocol-doc-relayed-missing-fix.md`
  (dort unter "Offen" der größere §3-Rückstellpunkt benannt).

## Offen (bewusst nicht mitbehoben)
- Unverändert: die beiden bereits mehrfach vermerkten repo-übergreifenden
  Rückstellpunkte (Protokollerweiterung `lora_rx`/`wifi_ap`/`error`,
  veraltete `README.md`) sowie die beiden fremd-signierten Commits vom
  18.11. auf `origin/main`.
- `RF_PROTOCOL.md` §3 bleibt weiterhin unvollständig: GPS (0x4x,
  `UkfeRfCmdGpsStatus`/`GpsWardrive`), USB/HID (0x5x,
  `HidPayload`/`HidDucky`/`HidStream`), LoRaWAN (0x60, `LoraJoin`),
  Remote-ID (0x2B, `RidScan`) sowie mehrere Nachzügler in den bereits
  dokumentierten Kategorien (0x06 Reboot, 0x07 Ping, 0x11 LoraTx, 0x12–0x16
  SubGHz-Erweiterungen, 0x25–0x2A WiFi-Erweiterungen) fehlen weiterhin —
  jede dieser Kategorien bewusst als eigener, künftiger Teilschritt
  zurückgestellt statt in einem Schritt mitbehoben.
