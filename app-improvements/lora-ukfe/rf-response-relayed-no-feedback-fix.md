# lora-ukfe — UkfeRfRespRelayed loest ueberhaupt kein Notification-Feedback aus

## Was
Ich habe den in `rf-response-ack-result-ignored-feedback-fix.md` unter "Offen"
zurueckgestellten Nebenfund aufgegriffen: `UkfeRfRespRelayed`
(`rf/ukfe_rf.h:79`, "args: uint8 orig_cmd, uint8 relay_ok", die
Hub/Relay-Empfangsquittung) loggt `relay_ok` zwar korrekt in die
`[RELAY]`-Zeile, loest aber in `uart_comm.c:40-43` ueberhaupt kein
`notification_message()` aus:

```c
case UkfeRfRespRelayed:
    snprintf(line, sizeof(line), "[RELAY] cmd=0x%02X ok=%u",
        m->arg_len > 0 ? m->args[0] : 0, m->arg_len > 1 ? m->args[1] : 0);
    break;
```

Das zurueckgestellte Entscheidungskriterium war, ob `UkfeRfRespRelayed`
ueberhaupt ein eigenes LED-Signal bekommen soll, da Relay-Quittungen haeufiger
auftreten koennten als direkte Acks. Dagegen spricht der Vergleich der beiden
Payload-Formen: `UkfeRfRespRelayed` (`orig_cmd`, `relay_ok`) hat exakt dieselbe
Form wie `UkfeRfRespAck` (`orig_cmd`, `result`) — beide sind pro ausgeloestem
Befehl genau einmal faellig, keine periodische Telemetrie wie
`UkfeRfRespStatus`. Ein Relay-Pfad erzeugt pro Befehl zusaetzlich zur
eigentlichen `UkfeRfRespAck` des Satelliten hoechstens eine weitere Antwort
desselben Typs, keine kontinuierliche Sendung. Ich behandle `relay_ok` daher
nach demselben Muster wie bereits `UkfeRfRespAck`.

## Nutzen
- Jede Hub/Relay-Weiterleitung eines Befehls zeigt jetzt tatsaechlich ein
  Feedback: gruenes Blinken bei angenommener Weiterleitung (`relay_ok != 0`),
  rotes Blinken, wenn der Hub die Weiterleitung nicht bestaetigen kann
  (`relay_ok == 0`). Vorher war das einzige Signal fuer einen gescheiterten
  Relay-Versuch ein manueller Blick in den Log-Screen — bei der schnellen
  Vor-Ort-Bedienung, fuer die das LED-Feedback gedacht ist, blieb ein
  gescheiterter Relay-Versuch unbemerkt und sah identisch zu einem einfach
  noch ausstehenden, aber letztlich erfolgreichen Befehl aus.
- Rein additiv: der Logzeilen-Text (`"[RELAY] cmd=.. ok=.."`) bleibt
  unveraendert, nur das bislang fehlende Notification-Feedback wird ergaenzt
  — keine Verhaltensaenderung an einer bereits funktionierenden Stelle, nur
  an der dokumentiert fehlenden.
- Bewusst dieselbe `relay_ok`-Interpretation wie im Fix-Code: jeder von Null
  verschiedene Wert zaehlt als Erfolg (boolesche "_ok"-Konvention), nicht nur
  exakt `1` — konsistent mit dem Feldnamen und unabhaengig von einer
  eventuellen kuenftigen Erweiterung auf mehrwertige Fehlercodes auf der
  Hub-Seite.

## Betroffene Dateien
- `uart_comm.c` — `handle_rf_response()`, Fall `UkfeRfRespRelayed`: `orig_cmd`
  und `relay_ok` werden jetzt in lokale Variablen vor dem `snprintf()`
  extrahiert (vorher inline in der Formatstring-Berechnung) und `relay_ok`
  wird zusaetzlich fuer die Wahl der Notification-Sequenz ausgewertet.

Keine Aenderung an `rf/ukfe_rf.h` (Enum/Wire-Format unveraendert), `rf/rf_comm.c`
(Frame-Validierung unveraendert) oder einer Scene — reine Lokallogik innerhalb
einer bestehenden `switch`-Verzweigung, derselbe Umfang wie beim bereits
behobenen `UkfeRfRespAck`-Fund.

## Patch
`rf-response-relayed-no-feedback-fix/uart_comm.patch` — gegen zwei frische,
unabhaengige Kopien von `G4MEOVER18/lora-ukfe` (`main`, `7a03e343`) sowohl mit
`git apply --check`/`git apply` als auch mit `patch -p1 --dry-run`/`patch -p1`
verifiziert; `md5sum` der gepatchten `uart_comm.c` in beiden Kopien identisch
(`991d0b3b438e2840ddcb9d204fd714b9`). Baut auf demselben Commit auf wie der
noch nicht uebernommene `UkfeRfRespAck`-Fix und ueberschneidet sich nicht mit
dessen Hunk (andere `case`-Verzweigung) — beide Patches lassen sich in
beliebiger Reihenfolge unabhaengig voneinander anwenden.

```diff
-    case UkfeRfRespRelayed:
-        snprintf(line, sizeof(line), "[RELAY] cmd=0x%02X ok=%u",
-            m->arg_len > 0 ? m->args[0] : 0, m->arg_len > 1 ? m->args[1] : 0);
+    case UkfeRfRespRelayed: {
+        uint8_t orig_cmd = m->arg_len > 0 ? m->args[0] : 0;
+        uint8_t relay_ok = m->arg_len > 1 ? m->args[1] : 0;
+        snprintf(line, sizeof(line), "[RELAY] cmd=0x%02X ok=%u", orig_cmd, relay_ok);
+        notification_message(
+            app->notifications, relay_ok ? &sequence_blink_green_100 : &sequence_blink_red_100);
         break;
+    }
```

Kein neuer Include: `notification/notification_messages.h` ist bereits ueber
`lora_ukfe.h:13` eingebunden, `sequence_blink_green_100`/`sequence_blink_red_100`
werden in `uart_comm.c` im `UkfeRfRespAck`-Zweig bereits genutzt (bzw. sind es,
sobald der dortige Fix uebernommen ist — beide Sequenzen sind firmwareseitige
Standardsymbole, unabhaengig von der Reihenfolge, in der die beiden Patches
angewendet werden).

## Host-Repro
Reine Dispatch-/Formatierungslogik (kein UART-, Storage- oder GUI-Zugriff). Der
Relayed-Zweig von `handle_rf_response()` ist 1:1 mit den realen
`UkfeRfMessage`/`UkfeRfResp`-Definitionen aus `rf/ukfe_rf.h` nachgebaut;
`notification_message()` ist durch das Festhalten der gewaehlten Sequenz
(NONE/GREEN/RED) ersetzt:

```
$ gcc -std=c11 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -O0 -o repro repro.c && ./repro
BUG:  Erfolg (ok=1)       -> ALT=NONE (kein Feedback!) NEU=GREEN (Log sagt 'ok=1' in beiden Faellen identisch)
BUG:  Fehlschlag (ok=0)   -> ALT=NONE (kein Feedback!) NEU=RED
BUG:  Erfolg ok=255       -> ALT=NONE (kein Feedback!) NEU=GREEN (jeder truthy Wert, nicht nur 1)
OK:   arg_len=1 (ok fehlt) -> faellt auf ok=0 zurueck, ALT=NONE NEU=RED (bewusst ROT, nicht GRUEN -- unbestaetigt)
OK:   arg_len=0 (komplett leer) -> ALT=NONE NEU=RED
Alle Szenarien bestaetigt (exit code 0)
```

Fuenf Szenarien: (1) erfolgreiche Weiterleitung (`relay_ok=1`) — ALT bleibt
stumm trotz geloggtem `ok=1`, NEU blinkt gruen; (2) fehlgeschlagene
Weiterleitung (`relay_ok=0`) — ALT bleibt ebenso stumm, NEU blinkt rot;
(3) beliebiger anderer truthy Wert (`relay_ok=255`) — zeigt, dass die
Erfolgs-Interpretation an jedem Wert != 0 haengt, nicht nur an exakt `1`;
(4) truncated Frame ohne `relay_ok`-Byte (`arg_len=1`) — faellt in beiden
Versionen bewusst auf `relay_ok=0` zurueck (fixes 40-Byte-Array, kein OOB, nur
ein Default-Fallback), NEU zeigt dadurch bewusst ROT statt GRUEN — umgekehrter
Default verglichen mit dem `UkfeRfRespAck`-Fix (dort faellt `res=0` auf GRUEN),
aber konsistent mit der jeweils eigenen 0-Bedeutung des Feldes (`result`:
0=ok; `relay_ok`: 0=nicht ok); (5) komplett leerer Frame (`arg_len=0`), gleiches
Verhalten wie (4). Bei `-O0` und `-O1` identischer Output, keine
Compiler-Warnungen, keine Sanitizer-Befunde — in
`repro-rf-response-relayed-no-feedback/repro.c`.

Funktionaler Test danach lokal auf dem Flipper: Hub/Satelliten-Firmware so
veraendern (oder per Testskript simulieren), dass sie auf einen relayten Befehl
einmal `UkfeRfRespRelayed` mit `relay_ok=1` und einmal mit `relay_ok=0` sendet;
vor dem Patch bleibt die Flipper-LED in beiden Faellen dunkel, nach dem Patch
blinkt sie im Erfolgsfall gruen und im Fehlerfall rot — bei unveraendertem
Logtext in beiden Faellen.

## Risiko
- Sehr niedrig: zwei lokale Variablen zusaetzlich extrahiert, eine neue
  `notification_message()`-Zeile mit zwei bereits im Baum verfuegbaren, im
  `UkfeRfRespAck`-Zweig bereits genutzten Sequenzen. Kein neuer Include, keine
  Signatur-, Protokoll- oder Speicheraenderung.
- Einzige Verhaltensaenderung: eine bislang stumme Antwort blinkt jetzt. Sollte
  sich in der Praxis zeigen, dass Relay-Quittungen tatsaechlich deutlich
  haeufiger als direkte Acks auftreten und das Blinken dadurch als stoerend
  auffaellt, waere eine kuenftige Verfeinerung (z. B. eine kuerzere/leisere
  eigene Sequenz statt der Ack-Sequenzen) ein eigenstaendiger, rein additiver
  Folgeschritt — der hier gelieferte Fix aendert dafuer nichts an Protokoll
  oder Datenstruktur, nur die gewaehlte `NotificationSequence` liesse sich
  spaeter ersetzen.
- Kein Sicherheits-/Missbrauchsrisiko: reine Notification-Auswahllogik, keine
  Funk-, Authentifizierungs- oder Speicheraenderung.

## Testhinweis
Siehe Host-Repro oben (vollstaendig ohne Hardware verifizierbar). Fuer den
vollen funktionalen Test lokal patchen (dieser Patch ist unabhaengig vom noch
nicht uebernommenen `UkfeRfRespAck`-Fix anwendbar), mit `ufbt`/`fbt` bauen und
flashen, dann wie oben beschrieben eine echte (oder simulierte) Relay-Quittung
vom Hub auslösen und das LED-Feedback gegen den Logtext vergleichen.

## Quelle
- `G4MEOVER18/lora-ukfe` (main, `7a03e343`): `uart_comm.c`
  (`handle_rf_response()`, Fall `UkfeRfRespRelayed`), `rf/ukfe_rf.h`
  (`UkfeRfResp`-Enum-Kommentar, Vergleich der Payload-Form mit `UkfeRfRespAck`),
  `lora_ukfe.h` (Bestaetigung, dass `notification_message.h` bereits
  eingebunden ist), `rf/RF_PROTOCOL.md` (Antworttabelle in §4 listet
  `UkfeRfRespRelayed` nicht auf — veraltet/unvollstaendig, siehe "Offen").
  Eigener vorheriger Fund `rf-response-ack-result-ignored-feedback-fix.md`
  (Ausgangspunkt dieses Fixes).

## Offen (bewusst nicht mitbehoben)
- Unveraendert: die beiden bereits mehrfach vermerkten repo-uebergreifenden
  Rueckstellpunkte (Protokollerweiterung `lora_rx`/`wifi_ap`/`error`, veraltete
  `README.md`) sowie die beiden fremd-signierten Commits vom 18.11. auf
  `origin/main`.
- Neu aus diesem Fund: `rf/RF_PROTOCOL.md` §4 (Antworttabelle) listet
  `UkfeRfRespRelayed` (0x82) gar nicht auf, obwohl der Header es seit
  Einfuehrung des Binaerprotokolls kennt — reine Dokumentationsluecke, kein
  Code-Fund, fuer eine kuenftige Sitzung zurueckgestellt.
- Die oben unter "Risiko" skizzierte moegliche Verfeinerung (eigene,
  von `UkfeRfRespAck` unterscheidbare Notification-Sequenz, falls sich
  Relay-Quittungen in der Praxis als deutlich haeufiger erweisen) bewusst
  nicht vorgezogen, da ohne Hub-/Satelliten-Firmware-Quelltext in diesem
  Oekosystem nicht belegbar, wie oft `UkfeRfRespRelayed` tatsaechlich pro
  Sitzung auftritt.
