// Host-Repro: RX-Dispatch fuer UkfeRfRespAck (0x80) in lora-ukfe/uart_comm.c,
// handle_rf_response(). Reine Formatierungs-/Feedback-Logik (kein UART/Storage/
// GUI-Zugriff) -- bildet ALT (Ist-Zustand seit der Binaer-RX-Migration, Commit
// 0dba410a) und NEU (mit dem hier dokumentierten Fix) 1:1 nach. Statt echter
// `notification_message()`-Aufrufe wird nur festgehalten, WELCHE Sequenz
// ausgeloest wuerde (NONE/GREEN/RED) -- das reicht, um die Fehlklassifikation zu
// beweisen, ohne Flipper-GUI/Notification-Subsystem zu brauchen.
//
// Zeigt:
//   1) BUG (ALT): `UkfeRfRespAck` liest `args[1]` (laut `rf/ukfe_rf.h:77`
//      "args: uint8 orig_cmd, uint8 result(0=ok)") korrekt in die Logzeile
//      ("res=%u"), wertet das Ergebnis aber nie aus -- jede Ack-Antwort blinkt
//      GRUEN, auch wenn `result != 0` (Befehl auf dem Hub/Satelliten
//      fehlgeschlagen). Visuelles Feedback und geloggter Text widersprechen sich.
//   2) FIX (NEU): blinkt GRUEN nur bei `result == 0`, sonst ROT -- exakt das
//      Muster, das der alte (mittlerweile toten) JSON-Pfad fuer das aequivalente
//      `trigger_ack`-Event bereits hatte (`json_parse.c:handle_trigger_ack()`,
//      `ok ? sequence_blink_green_100 : sequence_blink_red_100`).
//   3) Logzeilen-Text bleibt in beiden Versionen identisch ("[ACK] cmd=.. res=..")
//      -- der Fix aendert nur das Notification-Feedback, nicht das Log-Format.
//   4) Fehlendes Result-Byte (arg_len <= 1, z. B. truncated Frame) faellt in
//      beiden Versionen auf res=0 zurueck (bestehendes Default-Verhalten,
//      bewusst unveraendert) -- damit GRUEN, nicht ROT.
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
    UkfeRfRespAck     = 0x80, // args: uint8 orig_cmd, uint8 result(0=ok)
    UkfeRfRespStatus  = 0x81,
    UkfeRfRespRelayed = 0x82,
    UkfeRfRespPayload = 0x84,
    UkfeRfRespScanHit = 0x90,
};

// Ersatz fuer die beiden in uart_comm.c verwendeten NotificationSequence-Zeiger.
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

// ---- ALT: handle_rf_response()-Ack-Zweig vor dem Fix (Ist-Zustand) ----
static void handle_ack_old(AppState* app, const UkfeRfMessage* m) {
    char line[96];
    snprintf(line, sizeof(line), "[ACK] cmd=0x%02X res=%u",
        m->arg_len > 0 ? m->args[0] : 0, m->arg_len > 1 ? m->args[1] : 0);
    app->last_notify = NOTIFY_GREEN; // BUG: immer gruen, unabhaengig von res
    strlcpy_local(app->last_line, line, sizeof(app->last_line));
    app->log_lines++;
}

// ---- NEU: handle_rf_response()-Ack-Zweig mit dem hier dokumentierten Fix ----
static void handle_ack_new(AppState* app, const UkfeRfMessage* m) {
    char line[96];
    uint8_t orig_cmd = m->arg_len > 0 ? m->args[0] : 0;
    uint8_t res = m->arg_len > 1 ? m->args[1] : 0;
    snprintf(line, sizeof(line), "[ACK] cmd=0x%02X res=%u", orig_cmd, res);
    app->last_notify = (res == 0) ? NOTIFY_GREEN : NOTIFY_RED;
    strlcpy_local(app->last_line, line, sizeof(app->last_line));
    app->log_lines++;
}

static UkfeRfMessage make_ack(uint8_t orig_cmd, uint8_t result, uint8_t arg_len) {
    UkfeRfMessage m = {0};
    m.cmd = UkfeRfRespAck;
    m.args[0] = orig_cmd;
    m.args[1] = result;
    m.arg_len = arg_len; // frei waehlbar fuer den Trunkierungs-Randfall (Szenario 5)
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
    // ---- Szenario 1: Erfolgs-Ack (orig_cmd=0x05 PayloadRun, result=0) --
    //      ALT und NEU blinken beide gruen (kein Unterschied im Erfolgsfall) ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_ack(0x05, 0, 2);
        handle_ack_old(&old_app, &f);
        handle_ack_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[ACK] cmd=0x05 res=0") == 0);
        assert(strcmp(new_app.last_line, "[ACK] cmd=0x05 res=0") == 0);
        assert(old_app.last_notify == NOTIFY_GREEN);
        assert(new_app.last_notify == NOTIFY_GREEN);
        printf("OK:   Erfolg (res=0)      -> ALT=%s NEU=%s (beide korrekt)\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 2: BUG -- Fehlschlags-Ack (orig_cmd=0x02 Trigger, result=1)
    //      -- ALT blinkt trotzdem gruen, obwohl die Logzeile "res=1" zeigt ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_ack(0x02, 1, 2);
        handle_ack_old(&old_app, &f);
        handle_ack_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[ACK] cmd=0x02 res=1") == 0);
        assert(old_app.last_notify == NOTIFY_GREEN); // BUG: Widerspruch zum geloggten "res=1"
        assert(new_app.last_notify == NOTIFY_RED);   // FIX: stimmt mit der Logzeile ueberein
        printf("BUG:  Fehlschlag (res=1)  -> ALT=%s (falsch-positiv!) NEU=%s "
               "(Log sagt 'res=1' in beiden Faellen identisch)\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 3: BUG -- beliebiger Fehlercode != 1 (result=0xFF) zeigt
    //      denselben Widerspruch, nicht nur fuer result=1 ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_ack(0x14, 0xFF, 2);
        handle_ack_old(&old_app, &f);
        handle_ack_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[ACK] cmd=0x14 res=255") == 0);
        assert(old_app.last_notify == NOTIFY_GREEN);
        assert(new_app.last_notify == NOTIFY_RED);
        printf("BUG:  Fehlercode res=255 -> ALT=%s (falsch-positiv!) NEU=%s\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 4: Randfall -- Frame ohne Result-Byte (arg_len=1, nur
    //      orig_cmd vorhanden) faellt in beiden Versionen auf res=0 zurueck,
    //      bleibt also bewusst GRUEN statt ROT (kein neues Verhalten) ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = make_ack(0x07, 0x00, 1); // result-Byte fehlt im Frame
        f.args[1] = 0xAB; // vorbelegter/veralteter Puffer-Inhalt, darf NICHT gelesen werden
        handle_ack_old(&old_app, &f);
        handle_ack_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[ACK] cmd=0x07 res=0") == 0);
        assert(strcmp(new_app.last_line, "[ACK] cmd=0x07 res=0") == 0);
        assert(old_app.last_notify == NOTIFY_GREEN);
        assert(new_app.last_notify == NOTIFY_GREEN);
        printf("OK:   arg_len=1 (res fehlt) -> faellt auf res=0 zurueck, ALT=%s "
               "NEU=%s (unveraendertes Default-Verhalten)\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    // ---- Szenario 5: Randfall -- komplett leerer Frame (arg_len=0) ----
    {
        AppState old_app = {0}, new_app = {0};
        UkfeRfMessage f = {0};
        f.cmd = UkfeRfRespAck;
        f.arg_len = 0;
        handle_ack_old(&old_app, &f);
        handle_ack_new(&new_app, &f);

        assert(strcmp(old_app.last_line, "[ACK] cmd=0x00 res=0") == 0);
        assert(strcmp(new_app.last_line, "[ACK] cmd=0x00 res=0") == 0);
        assert(old_app.last_notify == NOTIFY_GREEN);
        assert(new_app.last_notify == NOTIFY_GREEN);
        printf("OK:   arg_len=0 (komplett leer) -> ALT=%s NEU=%s\n",
            notify_name(old_app.last_notify), notify_name(new_app.last_notify));
    }

    printf("Alle Szenarien bestaetigt (exit code 0)\n");
    return 0;
}
