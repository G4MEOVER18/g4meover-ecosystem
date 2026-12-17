// Host-Repro: RX-Dispatch fuer UkfeRfRespRelayed (0x82) in lora-ukfe/uart_comm.c,
// handle_rf_response(). Reine Formatierungs-/Feedback-Logik (kein UART/Storage/
// GUI-Zugriff) -- bildet ALT (Ist-Zustand, Commit 7a03e343) und NEU (mit dem hier
// dokumentierten Fix) 1:1 nach. Statt echter `notification_message()`-Aufrufe wird
// nur festgehalten, WELCHE Sequenz ausgeloest wuerde (NONE/GREEN/RED) -- das reicht,
// um die Luecke zu beweisen, ohne Flipper-GUI/Notification-Subsystem zu brauchen.
//
// Zeigt:
//   1) BUG (ALT): `UkfeRfRespRelayed` liest `args[1]` (laut `rf/ukfe_rf.h:79`
//      "args: uint8 orig_cmd, uint8 relay_ok") korrekt in die Logzeile ("ok=%u"),
//      loest aber ueberhaupt KEIN Notification-Feedback aus -- weder bei
//      Erfolg (relay_ok != 0) noch bei Fehlschlag (relay_ok == 0). Anders als beim
//      bereits behobenen `UkfeRfRespAck`-Fund (dort widersprach ein immer-gruenes
//      Blinken dem geloggten Fehlercode) gibt es hier gar kein Feedback, mit dem
//      der Logtext in Widerspruch stehen koennte -- dieselbe Luecken-Familie,
//      anders gelagert.
//   2) FIX (NEU): blinkt GRUEN bei `relay_ok != 0` (Hub/Relay hat den Befehl zur
//      Weiterleitung angenommen), ROT bei `relay_ok == 0` (Weiterleitung
//      fehlgeschlagen) -- analog zum bereits etablierten Muster bei `UkfeRfRespAck`.
//   3) Logzeilen-Text bleibt in beiden Versionen identisch ("[RELAY] cmd=.. ok=..")
//      -- der Fix aendert nur das Notification-Feedback, nicht das Log-Format.
//   4) Anders als `relay_ok` keine Fehlercode-Konvention (0=ok) wie bei `result`,
//      sondern eine Boolesche "_ok"-Konvention (0=nicht ok, != 0=ok) -- ein
//      fehlendes/trunkiertes relay_ok-Byte faellt auf 0 zurueck und wird dadurch
//      bewusst als ROT (nicht erfolgreich bestaetigt) statt GRUEN interpretiert --
//      umgekehrter Default verglichen mit dem `UkfeRfRespAck`-Fix, aber fuer jedes
//      Feld jeweils konsistent mit dessen eigener 0-Bedeutung (Ack: 0=ok: Relay:
//      0=nicht ok).
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

// ---- Konstanten/Typen 1:1 aus rf/ukfe_rf.h ----
#define UKFE_RF_MAX_ARGS 40u

typedef struct {
    uint32_t counter;
    uint8_t  cmd;
    uint8_t  arg_len;
    uint8_t  args[UKFE_RF_MAX_ARGS];
} UkfeRfMessage;

enum {
    UkfeRfRespAck     = 0x80,
    UkfeRfRespStatus  = 0x81,
    UkfeRfRespRelayed = 0x82, // args: uint8 orig_cmd, uint8 relay_ok
    UkfeRfRespPayload = 0x84,
    UkfeRfRespScanHit = 0x90,
};

// Ersatz fuer die drei in uart_comm.c verwendeten NotificationSequence-Zeiger
// (bzw. deren Abwesenheit im ALT-Zweig).
typedef enum { NOTIFY_NONE, NOTIFY_GREEN, NOTIFY_RED } NotifyKind;

typedef struct {
    char last_line[96];
    NotifyKind last_notify;
    int  log_lines;
} AppState;

static void strlcpy_local(char* dst, const char* src, size_t cap) {
    size_t n = strlen(src);
    if(n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

// ---- ALT: handle_rf_response()-Relayed-Zweig vor dem Fix (Ist-Zustand) ----
static void handle_relayed_old(AppState* app, const UkfeRfMessage* m) {
    char line[96];
    snprintf(line, sizeof(line), "[RELAY] cmd=0x%02X ok=%u",
        m->arg_len > 0 ? m->args[0] : 0, m->arg_len > 1 ? m->args[1] : 0);
    // BUG: keine notification_message()-Zeile vorhanden -- app->last_notify
    // bleibt unveraendert (NOTIFY_NONE), unabhaengig von relay_ok.
    strlcpy_local(app->last_line, line, sizeof(app->last_line));
    app->log_lines++;
}

// ---- NEU: handle_rf_response()-Relayed-Zweig mit dem hier dokumentierten Fix ----
static void handle_relayed_new(AppState* app, const UkfeRfMessage* m) {
    char line[96];
    uint8_t orig_cmd = m->arg_len > 0 ? m->args[0] : 0;
    uint8_t relay_ok = m->arg_len > 1 ? m->args[1] : 0;
    snprintf(line, sizeof(line), "[RELAY] cmd=0x%02X ok=%u", orig_cmd, relay_ok);
    app->last_notify = relay_ok ? NOTIFY_GREEN : NOTIFY_RED;
    strlcpy_local(app->last_line, line, sizeof(app->last_line));
    app->log_lines++;
}

static UkfeRfMessage make_relayed(uint8_t orig_cmd, uint8_t relay_ok, uint8_t arg_len) {
    UkfeRfMessage m = {0};
    m.cmd = UkfeRfRespRelayed;
    m.args[0] = orig_cmd;
    m.args[1] = relay_ok;
    m.arg_len = arg_len; // frei waehlbar fuer den Trunkierungs-Randfall (Szenario 4)
    return m;
}

static const char* notify_name(NotifyKind k) {
    switch(k) {
    case NOTIFY_GREEN: return "GREEN";
    case NOTIFY_RED:    return "RED";
    default:            return "NONE";
    }
}

int main(void) {
    // ---- Szenario 1: BUG -- erfolgreiche Weiterleitung (orig_cmd=0x02 Trigger,
    //      relay_ok=1) -- ALT bleibt stumm, obwohl die Logzeile "ok=1" zeigt ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_relayed(0x02, 1, 2);
        handle_relayed_old(&old_app, &f);
        handle_relayed_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[RELAY] cmd=0x02 ok=1") == 0);
        assert(strcmp(new_app.last_line, "[RELAY] cmd=0x02 ok=1") == 0);
        assert(old_app.last_notify == NOTIFY_NONE); // BUG: kein Feedback trotz Erfolg
        assert(new_app.last_notify == NOTIFY_GREEN); // FIX: stimmt mit "ok=1" ueberein
        printf("BUG:  Erfolg (ok=1)       -> ALT=%s (kein Feedback!) NEU=%s "
               "(Log sagt 'ok=1' in beiden Faellen identisch)\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 2: BUG -- fehlgeschlagene Weiterleitung (orig_cmd=0x14 Jammer,
    //      relay_ok=0) -- ALT bleibt ebenso stumm ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_relayed(0x14, 0, 2);
        handle_relayed_old(&old_app, &f);
        handle_relayed_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[RELAY] cmd=0x14 ok=0") == 0);
        assert(old_app.last_notify == NOTIFY_NONE); // BUG: kein Feedback trotz Fehlschlag
        assert(new_app.last_notify == NOTIFY_RED);  // FIX: stimmt mit "ok=0" ueberein
        printf("BUG:  Fehlschlag (ok=0)   -> ALT=%s (kein Feedback!) NEU=%s\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 3: beliebiger truthy Wert != 1 (relay_ok=0xFF) zeigt denselben
    //      Erfolgsfall -- die boolesche "_ok"-Konvention haengt nicht an exakt 1 ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_relayed(0x05, 0xFF, 2);
        handle_relayed_old(&old_app, &f);
        handle_relayed_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[RELAY] cmd=0x05 ok=255") == 0);
        assert(old_app.last_notify == NOTIFY_NONE);
        assert(new_app.last_notify == NOTIFY_GREEN);
        printf("BUG:  Erfolg ok=255       -> ALT=%s (kein Feedback!) NEU=%s "
               "(jeder truthy Wert, nicht nur 1)\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 4: Randfall -- Frame ohne relay_ok-Byte (arg_len=1, nur
    //      orig_cmd vorhanden) faellt in beiden Versionen auf relay_ok=0 zurueck;
    //      ALT bleibt stumm wie immer, NEU zeigt bewusst ROT (nicht erfolgreich
    //      bestaetigt), nicht GRUEN -- umgekehrter Default verglichen mit dem
    //      bereits behobenen UkfeRfRespAck-Fix (dort faellt res=0 auf GRUEN), aber
    //      konsistent mit der eigenen 0-Bedeutung von relay_ok ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_relayed(0x07, 0x00, 1); // relay_ok-Byte fehlt im Frame
        f.args[1] = 0xAB; // vorbelegter/veralteter Puffer-Inhalt, darf NICHT gelesen werden
        handle_relayed_old(&old_app, &f);
        handle_relayed_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[RELAY] cmd=0x07 ok=0") == 0);
        assert(strcmp(new_app.last_line, "[RELAY] cmd=0x07 ok=0") == 0);
        assert(old_app.last_notify == NOTIFY_NONE);
        assert(new_app.last_notify == NOTIFY_RED);
        printf("OK:   arg_len=1 (ok fehlt) -> faellt auf ok=0 zurueck, ALT=%s "
               "NEU=%s (bewusst ROT, nicht GRUEN -- unbestaetigt)\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 5: Randfall -- komplett leerer Frame (arg_len=0) ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = {0};
        f.cmd = UkfeRfRespRelayed;
        f.arg_len = 0;
        handle_relayed_old(&old_app, &f);
        handle_relayed_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[RELAY] cmd=0x00 ok=0") == 0);
        assert(strcmp(new_app.last_line, "[RELAY] cmd=0x00 ok=0") == 0);
        assert(old_app.last_notify == NOTIFY_NONE);
        assert(new_app.last_notify == NOTIFY_RED);
        printf("OK:   arg_len=0 (komplett leer) -> ALT=%s NEU=%s\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    printf("Alle Szenarien bestaetigt (exit code 0)\n");
    return 0;
}
