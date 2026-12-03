# lora-ukfe — UkfeRfRespAck: Ergebnis-Byte wird geloggt, aber fuer das visuelle Feedback ignoriert

## Was
Ich habe den in `json-parse-dead-code-removal.md` unter "Offen" zurueckgestellten
Nebenfund aufgegriffen: "`UkfeRfRespAck` deckt laut Kommentar in `rf/ukfe_rf.h:77`
'args: uint8 orig_cmd, uint8 result' ab, `handle_rf_response()` liest aber `args[0]`
als `res` und loggt kein `orig_cmd`". Beim Gegenlesen direkt in `uart_comm.c:22-26`
zeigt sich: die Feldreihenfolge selbst (`args[0]` = `orig_cmd`, `args[1]` = `res`)
ist tatsaechlich korrekt und deckt sich mit dem Enum-Kommentar sowie der Logzeile
(`"[ACK] cmd=0x%02X res=%u"`) — der eigentliche, bislang nicht benannte Fund liegt
eine Zeile weiter:

```c
case UkfeRfRespAck:
    snprintf(line, sizeof(line), "[ACK] cmd=0x%02X res=%u",
        m->arg_len > 0 ? m->args[0] : 0, m->arg_len > 1 ? m->args[1] : 0);
    notification_message(app->notifications, &sequence_blink_green_100);
    break;
```

`result` wird korrekt in `res` extrahiert und in die Logzeile geschrieben — aber
**nirgends ausgewertet**. `notification_message()` loest unconditional
`sequence_blink_green_100` aus, unabhaengig davon, ob `result == 0` (Erfolg) oder
`result != 0` (der Befehl ist auf dem Hub/Satelliten fehlgeschlagen). Jede Ack-
Antwort blinkt gruen, selbst wenn im selben Log direkt darunter `res=1` (oder jeder
andere Fehlercode) steht — visuelles Feedback und geloggter Text widersprechen sich.

Gegenprobe gegen das Vorbild aus der (seit der Binaer-RX-Migration toten, siehe
`json-parse-dead-code-removal.md`) JSON-Aera: `handle_trigger_ack()` in
`json_parse.c:50-64` hat fuer das funktional aequivalente `trigger_ack`-Event genau
diese Fallunterscheidung bereits gehabt (`ok ? sequence_blink_green_100 :
sequence_blink_red_100`) — bei der Migration auf das Binaerprotokoll ist sie fuer
`UkfeRfRespAck` nicht mitgewandert. Per `grep -rn "RespAck"` ueber den gesamten Baum
bestaetigt: `handle_rf_response()` ist die einzige Stelle, die `UkfeRfRespAck`
verarbeitet — kein anderer Zustand (z. B. ein "letzter Trigger ok?"-Flag) haengt
davon ab, der Fund ist in sich abgeschlossen.

## Nutzen
- Jeder per Funk/UART ausgeloeste Befehl, der auf dem Hub/Satelliten fehlschlaegt
  (`UkfeRfCmdTrigger`, `UkfeRfCmdPayloadRun`, `UkfeRfCmdJammer`, `UkfeRfCmdReboot`,
  … — jeder der ueber `UkfeRfRespAck` quittierten Befehle), zeigt nach dem Fix
  tatsaechlich ein Fehlschlag-Signal (rotes Blinken) statt eines irrefuehrenden
  Erfolgs-Blinkens. Ohne diesen Fix ist das einzige verlaessliche Fehlersignal ein
  manueller Blick in den Log-Screen (`"[ACK] cmd=.. res=.."`) — das Notification-
  LED-Feedback, das fuer schnelle Vor-Ort-Bedienung ohne Blick aufs Display gedacht
  ist, zeigt durchgehend falsch-positiv Erfolg an.
- Rein additiv in der Fallunterscheidung: Erfolgsfall (`res == 0`) verhaelt sich
  exakt wie vorher (gruenes Blinken, identische Logzeile) — keine Verhaltens-
  aenderung fuer den bisher einzigen in der Praxis beobachtbaren Fall, da ein
  Hub/Satellit, der noch keine Fehlercodes != 0 sendet, weiterhin nur gruen sieht.

## Betroffene Dateien
- `uart_comm.c` — `handle_rf_response()`, Fall `UkfeRfRespAck`: `res` wird jetzt in
  eine lokale Variable vor dem `snprintf()` extrahiert und anschliessend fuer die
  Wahl der Notification-Sequenz ausgewertet.

Keine Aenderung an `rf/ukfe_rf.h` (Enum/Wire-Format unveraendert, der Kommentar war
bereits korrekt), `rf/rf_comm.c` (Frame-Validierung unveraendert) oder einer Scene —
reine Lokallogik innerhalb einer bestehenden `switch`-Verzweigung.

## Patch
`rf-response-ack-result-ignored-feedback-fix/uart_comm.patch` — gegen zwei frische,
unabhaengige Kopien von `G4MEOVER18/lora-ukfe` (`main`, `7a03e343`) sowohl mit
`git apply --check`/`git apply` als auch mit `patch -p1 --dry-run`/`patch -p1`
verifiziert; `md5sum` der gepatchten `uart_comm.c` in beiden Kopien und in der hier
geprueften Arbeitskopie identisch (`f43318340771b71ed0a76956e90eac29`).

```diff
-    case UkfeRfRespAck:
-        snprintf(line, sizeof(line), "[ACK] cmd=0x%02X res=%u",
-            m->arg_len > 0 ? m->args[0] : 0, m->arg_len > 1 ? m->args[1] : 0);
-        notification_message(app->notifications, &sequence_blink_green_100);
+    case UkfeRfRespAck: {
+        uint8_t orig_cmd = m->arg_len > 0 ? m->args[0] : 0;
+        uint8_t res = m->arg_len > 1 ? m->args[1] : 0;
+        snprintf(line, sizeof(line), "[ACK] cmd=0x%02X res=%u", orig_cmd, res);
+        notification_message(
+            app->notifications, res == 0 ? &sequence_blink_green_100 : &sequence_blink_red_100);
         break;
+    }
```

`sequence_blink_red_100` braucht keinen neuen Include: `notification/notification_messages.h`
ist bereits ueber `lora_ukfe.h:13` eingebunden und wird in `uart_comm.c` fuer
`sequence_blink_green_100` bereits genutzt.

## Host-Repro
Reine Dispatch-/Formatierungslogik (kein UART-, Storage- oder GUI-Zugriff). Der
Ack-Zweig von `handle_rf_response()` ist 1:1 mit den realen `UkfeRfMessage`/
`UkfeRfResp`-Definitionen aus `rf/ukfe_rf.h` nachgebaut; `notification_message()`
ist durch das Festhalten der gewaehlten Sequenz (NONE/GREEN/RED) ersetzt:

```
$ gcc -std=c11 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -O0 -o repro repro.c && ./repro
OK:   Erfolg (res=0)      -> ALT=GREEN NEU=GREEN (beide korrekt)
BUG:  Fehlschlag (res=1)  -> ALT=GREEN (falsch-positiv!) NEU=RED (Log sagt 'res=1' in beiden Faellen identisch)
BUG:  Fehlercode res=255 -> ALT=GREEN (falsch-positiv!) NEU=RED
OK:   arg_len=1 (res fehlt) -> faellt auf res=0 zurueck, ALT=GREEN NEU=GREEN (unveraendertes Default-Verhalten)
OK:   arg_len=0 (komplett leer) -> ALT=GREEN NEU=GREEN
Alle Szenarien bestaetigt (exit code 0)
```

Fuenf Szenarien: (1) Erfolgs-Ack — ALT/NEU identisch gruen; (2) Fehlschlags-Ack
(`res=1`) — ALT blinkt trotz geloggtem `res=1` falsch-positiv gruen, NEU korrekt
rot; (3) beliebiger anderer Fehlercode (`res=255`) — derselbe Widerspruch, zeigt
dass der Bug nicht an `res==1` haengt, sondern an jedem `res!=0`; (4) truncated
Frame ohne Result-Byte (`arg_len=1`) — faellt in beiden Versionen bewusst auf
`res=0` zurueck, liest NICHT den vorbelegten/veralteten Inhalt von `args[1]`
(fixes 40-Byte-Array, kein OOB, nur ein Default-Fallback); (5) komplett leerer
Frame (`arg_len=0`). Bei `-O0` und `-O1` identischer Output, keine Compiler-
Warnungen, keine Sanitizer-Befunde — in
`repro-rf-response-ack-result-ignored-feedback/repro.c`.

Funktionaler Test danach lokal auf dem Flipper: Hub/Satelliten-Firmware so
veraendern (oder per Testskript simulieren), dass sie auf einen Befehl einmal
`UkfeRfRespAck` mit `result=0` und einmal mit `result!=0` sendet; vor dem Patch
blinkt die Flipper-LED in beiden Faellen gruen, nach dem Patch nur im Erfolgsfall
gruen und im Fehlerfall rot — bei unveraendertem Logtext in beiden Faellen.

## Risiko
- Sehr niedrig: eine lokale Variable zusaetzlich extrahiert, eine bestehende
  `notification_message()`-Zeile um eine bereits im Baum verfuegbare, in der App
  an keiner anderen Stelle verwendete Sequenz (`sequence_blink_red_100`) erweitert.
  Kein neuer Include, keine Signatur-, Protokoll- oder Speicheraenderung.
- Keine Verhaltensaenderung im bislang einzigen beobachtbaren Fall (`result == 0`,
  da bislang kein hier bekannter Hub/Satellit `result != 0` sendet) — der Fix wird
  erst sichtbar, sobald die Gegenseite tatsaechlich Fehlercodes meldet. Bis dahin
  rein vorbeugend: er verhindert, dass ein kuenftiger Fehlercode auf der Hub-Seite
  stillschweigend als Erfolg angezeigt wird.
- Kein Sicherheits-/Missbrauchsrisiko: reine Notification-Auswahllogik, keine
  Funk-, Authentifizierungs- oder Speicheraenderung.

## Testhinweis
Siehe Host-Repro oben (vollstaendig ohne Hardware verifizierbar). Fuer den vollen
funktionalen Test lokal patchen, mit `ufbt`/`fbt` bauen und flashen, dann wie oben
beschrieben einen echten (oder simulierten) Fehlschlag-Ack vom Hub/Satelliten
auslösen und das LED-Feedback gegen den Logtext vergleichen.

## Quelle
- `G4MEOVER18/lora-ukfe` (main, `7a03e343`): `uart_comm.c`
  (`handle_rf_response()`, Fall `UkfeRfRespAck`), `rf/ukfe_rf.h`
  (`UkfeRfResp`-Enum-Kommentar, Gegenprobe fuer die Feldreihenfolge), `lora_ukfe.h`
  (Bestaetigung, dass `notification_message.h` bereits eingebunden ist), eigener
  vorheriger Fund `json-parse-dead-code-removal.md` (Ausgangspunkt dieses Fixes,
  sowie `json_parse.c:handle_trigger_ack()` als Vorbild fuer die korrekte
  Gruen-/Rot-Fallunterscheidung).

## Offen (bewusst nicht mitbehoben)
- Unveraendert: Protokollerweiterung fuer `lora_rx`/`wifi_ap`/`error` (siehe
  `json-parse-dead-code-removal.md`) — repo-uebergreifender Rueckstellpunkt, braucht
  ein Gegenstueck auf der Hub-Firmware.
- Unveraendert aus `json-parse-dead-code-removal.md`: veraltete `README.md`
  (beschreibt noch das alte JSON-Protokoll).
- Neu aus diesem Fund: `UkfeRfRespRelayed` (`rf/ukfe_rf.h:79`, "args: uint8
  orig_cmd, uint8 relay_ok") loggt `relay_ok` zwar in die `[RELAY]`-Zeile, loest
  aber ueberhaupt kein Notification-Feedback aus (weder gruen noch rot) — anders
  gelagert als der hier behobene Fund (kein Widerspruch zwischen Log und
  Feedback, da schlicht keines existiert), aber dieselbe Familie von Luecken.
  Fuer eine kuenftige Sitzung zurueckgestellt, da zuerst zu klaeren ist, ob
  `UkfeRfRespRelayed` ueberhaupt ein eigenes LED-Signal bekommen soll oder
  bewusst stumm bleiben soll (Relay-Quittungen koennen haeufiger auftreten als
  direkte Acks).
