# lora-ukfe — RF_PROTOCOL.md §4 listet UkfeRfRespRelayed (0x82) nicht auf

## Was
Ich habe den in `rf-response-relayed-no-feedback-fix.md` unter "Offen"
zurückgestellten Dokumentationsfund aufgegriffen: `rf/RF_PROTOCOL.md` §4
("Responses (Heltec → Flipper)") listet die Antworttabelle ACK (0x80),
STATUS_RESP (0x81), PAYLOAD_ITEM (0x84), SCAN_HIT (0x90) — aber nicht
RELAYED (0x82), obwohl `rf/ukfe_rf.h` dieses Antwort-Enum-Mitglied bereits
seit Einführung des Binärprotokolls kennt:

```c
UkfeRfRespRelayed    = 0x82,  // args: uint8 orig_cmd, uint8 relay_ok — Hub/Relay-Empfangsquittung
```

Per `grep -rn "0x82\|RespRelayed"` über den gesamten Baum bestätigt: der
Header ist die einzige vollständige Quelle für dieses Antwort-Byte —
`RF_PROTOCOL.md` ist die einzige Protokoll-Referenzdokumentation im Repo und
hat die Lücke seit mindestens der Einführung des `UkfeRfRespRelayed`-Handlers
in `uart_comm.c`. Reine Dokumentationslücke, kein Code-Fund: die Firmware auf
beiden Seiten verhält sich unverändert, nur die Referenztabelle war
unvollständig.

## Nutzen
- Wer `RF_PROTOCOL.md` als alleinige Referenz für die Heltec-Firmware (oder
  einen künftigen Satelliten) heranzieht, sieht jetzt alle vier auf
  Flipper-Seite behandelten Antwort-Codes vollständig und in Byte-Reihenfolge
  — vorher fehlte ausgerechnet der einzige Antwort-Code, der eine
  Hub/Relay-Topologie voraussetzt, was beim Nachbau einer
  Hub-Firmware zu einem unvollständig implementierten Antwortpfad führen
  könnte, ohne dass die Dokumentation einen Hinweis darauf gibt.
- Rein additiv: eine Tabellenzeile ergänzt, byte-sortiert zwischen
  STATUS_RESP (0x81) und PAYLOAD_ITEM (0x84) eingefügt, keine bestehende
  Zeile verändert.
- Payload-Beschreibung bewusst konsistent mit der bereits in
  `rf/ukfe_rf.h` vorhandenen Kommentarzeile (`orig_cmd`, `relay_ok`,
  "0=nicht ok") formuliert statt einer neuen eigenen Formulierung — gleiche
  Spaltenkonvention wie bei ACK (`result 1B (0=ok)`).

## Betroffene Dateien
- `rf/RF_PROTOCOL.md` — §4, Antworttabelle: eine Zeile ergänzt. Keine
  andere Zeile, kein anderer Abschnitt verändert. Keine Code-Datei betroffen.

## Patch
`rf-protocol-doc-relayed-missing-fix/RF_PROTOCOL.patch` — gegen zwei frische,
unabhängige Kopien von `G4MEOVER18/lora-ukfe` (`main`, `7a03e343`) sowohl mit
`git apply --check`/`git apply` als auch mit `patch -p1 --dry-run`/`patch -p1`
verifiziert; `md5sum` der gepatchten `rf/RF_PROTOCOL.md` in beiden Kopien
identisch (`2c25c3048fac39f39a84c13451e8829b`). Überschneidet sich nicht mit
den Hunks der beiden noch nicht lokal übernommenen `uart_comm.c`-Patches
(`UkfeRfRespAck`/`UkfeRfRespRelayed`-Feedback-Fixes aus den letzten zwei
Sitzungen) — andere Datei, unabhängig anwendbar.

```diff
 | ACK | 0x80 | orig_cmd 1B, result 1B (0=ok) |
 | STATUS_RESP | 0x81 | mode 1B, busy 1B, batt 1B, rssi 1B |
+| RELAYED | 0x82 | orig_cmd 1B, relay_ok 1B (0=nicht ok) — Hub/Relay-Empfangsquittung |
 | PAYLOAD_ITEM | 0x84 | idx 1B, name-string (ALEN) |
 | SCAN_HIT | 0x90 | freq/ch 4B, rssi 1B |
```

## Risiko
- Keins: reine Markdown-Tabellenergänzung in einer Referenzdokumentation,
  keine Code-, Protokoll- oder Verhaltensänderung auf Flipper- oder
  Heltec-Seite. Kein Build-, Flash- oder Funktionstest nötig, um die
  Korrektheit zu prüfen — die neue Zeile ist Zeile für Zeile aus der
  bestehenden `UkfeRfResp`-Enum-Definition in `rf/ukfe_rf.h` übernommen.

## Testhinweis
Vollständig ohne Hardware und ohne Build überprüfbar: die neue Tabellenzeile
gegen `rf/ukfe_rf.h` (`UkfeRfRespRelayed = 0x82`, Kommentar `orig_cmd,
relay_ok`) und gegen `uart_comm.c` (`handle_rf_response()`, Fall
`UkfeRfRespRelayed`) gegenlesen — Wert, Argumentreihenfolge und
0-Bedeutung müssen übereinstimmen. Lokal: Patch anwenden, `git diff`/Vorschau
der Markdown-Tabelle gegenlesen, committen.

## Quelle
- `G4MEOVER18/lora-ukfe` (main, `7a03e343`): `rf/RF_PROTOCOL.md` (§4,
  Antworttabelle), `rf/ukfe_rf.h` (`UkfeRfResp`-Enum, Kommentar zu
  `UkfeRfRespRelayed`), `uart_comm.c` (`handle_rf_response()`, Fall
  `UkfeRfRespRelayed`, zur Bestätigung der tatsächlich implementierten
  Payload-Form). Eigener vorheriger Fund `rf-response-relayed-no-feedback-fix.md`
  (dort unter "Offen" zurückgestellt).

## Offen (bewusst nicht mitbehoben)
- Unverändert: die beiden bereits mehrfach vermerkten repo-übergreifenden
  Rückstellpunkte (Protokollerweiterung `lora_rx`/`wifi_ap`/`error`, veraltete
  `README.md`) sowie die beiden fremd-signierten Commits vom 18.11. auf
  `origin/main`.
- `RF_PROTOCOL.md` §3 (Commands-Tabelle, Flipper → Heltec) ist deutlich
  unvollständiger als §4: sie listet nur 11 der inzwischen in `rf/ukfe_rf.h`
  definierten ~38 `UkfeRfCmd`-Werte (z. B. fehlen die komplette
  Bluetooth/BLE-Kategorie 0x3x, GPS 0x4x, USB/HID 0x5x, LoRaWAN 0x6x,
  Remote-ID 0x2B sowie mehrere Nachzügler in den bereits dokumentierten
  Kategorien 0x0x/0x1x/0x2x). Das ist kein einzelner, eng umgrenzter
  Dokumentationsfund mehr wie die hier behobene Lücke, sondern eine deutlich
  größere Nachzieh-Arbeit (Abgleich jeder einzelnen Kategorie gegen die
  jeweilige Satelliten-Implementierung) — bewusst als eigener, größerer
  Rückstellpunkt für eine künftige Sitzung vermerkt statt hier mit
  erledigt.
