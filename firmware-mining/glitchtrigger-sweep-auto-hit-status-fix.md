# Glitch Trigger — Sweep-Ansicht unterscheidet nicht zwischen "Auto-Hit angefordert" und "Auto-Hit tatsächlich verbunden"

## Was

Den in `ideas/glitchtrigger-fault-injection-app-status.md` (Fund Punkt 2) und
`firmware-mining/glitchtrigger-expansion-conflict-fix.md` (Abschnitt "Compoundierender
Befund") bereits dokumentierten, aber bewusst zurückgestellten UI-Befund jetzt behoben: die
Sweep-Ansicht von **Glitch Trigger** (`at0m-b0mb/GlitchTrigger-FlipperZero`, App-ID
`glitch_trigger`) zeigte das "A"-(Auto-Hit)-Abzeichen allein nach der Nutzerabsicht
(`GlitchParams.auto_hit`) an — unabhängig davon, ob die UART-Feedback-Quelle tatsächlich
verbunden ist. Schlägt `glitch_serial_start()` fehl (z. B. durch den bereits im
Expansion-Conflict-Fix behobenen Ressourcenkonflikt, oder aus jedem anderen Grund), lief eine
unbeaufsichtigte Sweep-Kampagne beliebig lange mit Hit-Rate 0 %, ohne dass am Bildschirm
erkennbar war, ob das Zielboard tatsächlich immun ist oder der Feedback-Kanal nie verbunden hat
— genau das vom README als Hauptnutzen beworbene "hands-off"-Szenario.

## Nutzen für mich

Schließt den letzten offenen Rückstellpunkt aus der Glitch-Trigger-Kategorie
("Fault Injection / Glitching") vor der lokalen Bauprobe ab. Verhindert, dass eine unbeaufsichtigt
laufende Sweep-Kampagne einen stillen Verbindungsausfall für ein negatives Testergebnis am
Zielboard hält — gerade bei Secure-Boot-/Readout-Protection-Studien an eigener Hardware ein
relevanter Unterschied (ein Fehlschlag wegen nicht verbundenem Feedback-Kanal ist kein Befund
über das Zielboard).

## Betroffene Dateien

- `views/sweep_view.h` — neue Funktionsdeklaration `sweep_view_set_auto_degraded()`.
- `views/sweep_view.c` — neues Modellfeld `auto_degraded`, neuer Setter, Anzeigelogik des
  "A"-Abzeichens erweitert (Text und Füllung abhängig von `auto_degraded`, Chip-Breite jetzt
  wie beim "RUN"/"PAUSE"-Zustand aus der tatsächlichen Textbreite berechnet statt fest auf den
  Einzelbuchstaben "A" verdrahtet).
- `scenes/glitch_scene_sweep.c` — `glitch_sweep_push()` berechnet den neuen Degraded-Zustand
  aus bereits vorhandenem Zustand (`s_auto`, `app->params.fb_source`, `s_uart`) und übergibt ihn
  an die View.

## Fund im Detail

`scenes/glitch_scene_sweep.c::glitch_sweep_push()` rief bislang ausschließlich
`sweep_view_set_auto(app->sweep_view, s_auto)` auf — `s_auto` ist `app->params.auto_hit`, also
reine Nutzerabsicht aus `glitch_sweep_reset()`. Der tatsächliche Verbindungsstatus der
UART-Feedback-Quelle steckt in der zusätzlichen, bereits vorhandenen Statik-Variable `s_uart`
(`glitch_scene_sweep.c:27`), die in `glitch_scene_sweep_on_enter()` auf das Ergebnis von
`glitch_serial_start()` gesetzt wird und bei jedem Restart (`SweepEvtRestart`) erneut gesetzt
werden kann — dieser Wert erreichte die View bislang nie. Bei GPIO-Feedback (`fb_source ==
GlitchFbPin`) gibt es dagegen kein Verbindungskonzept — `glitch_engine_feedback_hit()` liest
den Pin direkt, kein Start/Fehlschlag-Zustand, also auch keine Degradation möglich.

Gegenprobe im selben Auszug: direkt daneben zeigt das "RUN"/"PAUSE"-Abzeichen bereits korrekt
einen echten Laufzeitzustand (`m->running`) statt nur einer statischen Absicht — die App hatte
das Muster "Badge spiegelt tatsächlichen Zustand" also bereits für einen anderen Wert etabliert,
nur beim Auto-Hit-Abzeichen fehlte es.

## Fix

Additiv, analog zum bereits etablierten Chip-Muster der Datei (vgl. "RUN"/"PAUSE"-Abzeichen,
das ebenfalls `filled` zur Zustandsunterscheidung nutzt):

- `views/sweep_view.h`: neue Deklaration `void sweep_view_set_auto_degraded(SweepView* v, bool degraded);`.
- `views/sweep_view.c`:
  - `SweepModel` um `bool auto_degraded;` erweitert.
  - Neuer Setter `sweep_view_set_auto_degraded()`, identisches Muster zu `sweep_view_set_auto()`.
  - `sweep_view_draw()`: das "A"-Abzeichen zeigt bei `auto_degraded == true` den Text `"A!"`
    statt `"A"` und wird — wie bereits beim "RUN"-Zustand — gefüllt (`filled = true`) statt als
    Rahmen gezeichnet, macht den Zustand also sowohl textuell als auch optisch unterscheidbar.
    Die Chip-Breite wird jetzt aus der tatsächlichen Textbreite (`canvas_string_width()`)
    berechnet statt der bisherigen festen Konstante `14`, die nur für den Einzelbuchstaben "A"
    passte — notwendig, da `"A!"` breiter ist, und zugleich eine Vereinheitlichung mit dem
    bereits für "RUN"/"PAUSE"/"2D" genutzten Breitenberechnungs-Muster in derselben Funktion.
- `scenes/glitch_scene_sweep.c`: `glitch_sweep_push()` berechnet und übergibt den Degraded-Status
  aus bereits vorhandenen Werten — kein neuer Zustand, keine neue Speicherung:
  ```c
  sweep_view_set_auto_degraded(
      app->sweep_view, s_auto && app->params.fb_source == GlitchFbUart && !s_uart);
  ```
  Degradiert ist der Zustand also genau dann, wenn Auto-Hit angefordert ist (`s_auto`), die
  Feedback-Quelle UART ist, und der UART-Watcher nicht aktiv ist (`!s_uart`) — bei GPIO-Feedback
  immer `false` (kein Verbindungskonzept), bei erfolgreich verbundenem UART-Watcher ebenfalls
  `false`.

Patch (`firmware-mining/glitchtrigger-sweep-auto-hit-status-fix/glitchtrigger_sweep_auto_status.patch`)
gegen zwei frische, unabhängige Zweitkopien von `at0m-b0mb/GlitchTrigger-FlipperZero` (Tag `v1.3`,
Commit `c40b64b` — derselbe geprüfte Stand wie beim Expansion-Conflict-Fix) per `git apply --check`/
`git apply` (eine Kopie) UND per `patch -p1 --dry-run`/`patch -p1` (zweite, unabhängig frisch
geklonte Kopie) verifiziert, Ergebnis laut `md5sum` aller drei betroffenen Dateien in beiden
Kopien und beiden Prüfmethoden byte-identisch.

## Host-Repro

Die eigentliche Firmware-UI (Canvas-Zeichnen, echte Zeichenbreiten aus dem Flipper-Font) ist
nicht host-nachstellbar — aber die vom Fix hinzugefügte **Entscheidungslogik** (wann der Zustand
als degradiert gilt, und welcher Badge-Text daraus folgt) ist reine Boolean-/String-Logik ohne
Hardware-Bezug und wird in
`firmware-mining/repro-glitchtrigger-sweep-auto-hit-status-fix/repro.c` eigenständig
nachgebildet (Ausdruck wortgleich aus dem Patch übernommen, nicht neu formuliert):

1. **Szenario aus dem ursprünglich dokumentierten Fund:** Auto-Hit an, Feedback-Quelle UART,
   `glitch_serial_start()` schlägt beim Eintritt fehl (`s_uart = false`) — über mehrere Ticks
   bleibt der neue Zustand korrekt `"A!"`/degradiert, während das alte Verhalten (`ALT`)
   ununterscheidbar `"A"` anzeigt. Rechts-Taste-Restart mit erfolgreicher Neuverbindung
   (`s_uart = true`) — Zustand kippt korrekt zurück auf `"A"`/nicht degradiert.
2. **Vollständige Wahrheitstabelle** über alle acht Kombinationen aus `s_auto`/`fb_source`/
   `s_uart`: GPIO-Feedback ist in keiner Kombination degradierbar; UART-Feedback ist nur bei
   `s_auto == true && s_uart == false` degradiert; bei `s_auto == false` wird das Abzeichen
   in beiden Varianten gar nicht angezeigt.
3. **ALT-vs-NEU-Abweichungszählung:** über denselben Acht-Zustands-Raum stimmen ALT (alte
   Badge-Logik) und NEU (neue Badge-Logik) in genau sieben von acht Zuständen überein und
   weichen in genau dem einen Fehlerfall ab (Auto an, UART, nicht verbunden) — bestätigt, dass
   der Fix rein additiv ist und keinen der bereits funktionierenden Pfade verändert.

Unter `gcc -std=c17 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined`
bei `-O0`/`-O1`: `31/31 Prüfungen bestanden`, `ALL CHECKS PASSED`, identischer Output beider
Optimierungsstufen, keine Compiler-Warnungen, keine Sanitizer-Befunde.

## Testhinweis (lokal)

1. `glitch_trigger` (mit diesem Patch UND dem bereits vorhandenen Expansion-Conflict-Fix) gegen
   die eigene `mntm-012`-Basis mit `ufbt`/`fbt` bauen, `applications/external/glitch_trigger/`
   wie gewohnt einbinden.
2. **Degradierten Zustand erzwingen:** in den Settings Auto-Hit aktivieren, Feedback-Quelle auf
   "UART" stellen, aber die UART-Pins (13 TX/14 RX) nicht mit einem Zielboard verbinden (oder ein
   Zielboard verwenden, das den Erfolgs-String nie sendet). Sweep starten — Abzeichen oben rechts
   muss `"A!"` (gefüllt/schwarzer Hintergrund) statt `"A"` (Rahmen) zeigen, solange kein
   Erfolgs-String erkannt wurde.
3. **Regressionsprobe GPIO-Feedback:** Feedback-Quelle auf "Pin" stellen, Auto-Hit aktiviert
   lassen — Abzeichen muss durchgehend als einfaches `"A"` (Rahmen, nicht degradiert) erscheinen,
   unabhängig vom tatsächlichen Pegel am Feedback-Pin (kein Verbindungskonzept bei GPIO).
4. **Regressionsprobe erfolgreiche UART-Verbindung:** ein Zielboard anschließen, das den in den
   Settings konfigurierten Erfolgs-String tatsächlich über UART sendet — Abzeichen muss als
   einfaches `"A"` (nicht degradiert) erscheinen, sobald `glitch_serial_start()` beim Eintritt in
   die Sweep-Szene erfolgreich war.
5. **Restart-Probe:** während eines laufenden, degradierten Sweeps (Schritt 2) ein Zielboard
   nachträglich anschließen und mit der Rechts-Taste neu starten — Abzeichen muss nach dem
   Restart auf `"A"` (nicht degradiert) wechseln, sofern `glitch_serial_start()` jetzt erfolgreich
   ist.
6. Auto-Hit insgesamt deaktiviert lassen (Settings) — kein Abzeichen sichtbar, wie vor diesem Fix
   (reine Sichtbarkeits-Regressionsprobe).

## Risiko

Niedrig. Rein additiv (ein neues Modellfeld, ein neuer Setter, eine erweiterte, aber
rückwärtskompatible Anzeigeentscheidung aus bereits vorhandenem Zustand) — ändert nichts an der
Puls-/Sweep-/Fault-Map-Logik selbst, nur an der Darstellung eines bereits vorhandenen,
bislang nicht angezeigten Zustands. Einziger Nebeneffekt: die Chip-Breite des Auto-Hit-Abzeichens
ist bei degradiertem Zustand breiter (`"A!"` statt `"A"`), wodurch die links davon liegenden
Abzeichen ("2D") geringfügig weiter nach links rutschen — bei einer maximalen zusätzlichen
Breite von wenigen Pixeln auf dem 128 px breiten Display ohne erkennbares Überlappungsrisiko
(Kopfzeile bleibt bei "RUN"+"A!"+"2D" deutlich unter der verfügbaren Breite).

## Sicherheitsrahmen

Reiner UI-/Informationsfund (kein Speicherfehler, keine Remote-Angriffsfläche) in einem
Werkzeug, das laut eigener Doku ausschließlich auf eigenen/autorisierten Entwicklungsboards zum
Einsatz kommt (CONSTRAINTS Punkt 5). Keine Kartendaten oder echten Zugangsdaten beteiligt.

## Offen

- Lokale Bauprobe sowie Beschaffung/Aufbau der MOSFET-/Gate-Driver-Crowbar-Stufe für den
  eigentlichen Hardware-Test weiterhin offen (siehe
  `ideas/glitchtrigger-fault-injection-app-status.md`, Abschnitt Testhinweis/Wiring) —
  unverändert aus den vorherigen Glitch-Trigger-Sitzungen.
- Mit diesem Fix ist der zuletzt aus der Glitch-Trigger-Kategorie offene Rückstellpunkt
  abgeschlossen; aus der Quelltextsichtung selbst (siehe
  `ideas/glitchtrigger-fault-injection-app-status.md`) sind keine weiteren eigenständigen Funde
  offen.

## Quelle

- `at0m-b0mb/GlitchTrigger-FlipperZero` (direktes GitHub-Repo, Tag `v1.3`, Commit `c40b64b`).
- Ursprüngliche Fundbeschreibung: `ideas/glitchtrigger-fault-injection-app-status.md` (Fund
  Punkt 2), `firmware-mining/glitchtrigger-expansion-conflict-fix.md` (Abschnitt
  "Compoundierender Befund").
