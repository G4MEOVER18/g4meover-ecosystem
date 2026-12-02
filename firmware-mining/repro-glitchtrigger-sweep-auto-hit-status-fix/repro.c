/* Host repro for the GlitchTrigger Sweep-view "Auto-hit requested vs actually
 * connected" UI fix (firmware-mining/glitchtrigger-sweep-auto-hit-status-fix.md).
 *
 * Not a memory-safety fix - the bug is a missing UI distinction, already
 * documented (not patched) in firmware-mining/glitchtrigger-expansion-conflict-fix.md:
 * scenes/glitch_scene_sweep.c called sweep_view_set_auto(app->sweep_view, s_auto)
 * with only the user's intent (GlitchParams.auto_hit), never with the actual
 * UART connection state (s_uart). A sweep campaign with fb_source == GlitchFbUart
 * whose glitch_serial_start() failed (see the Expansion-service conflict fix)
 * could run for hours at a 0% hit rate with no visible difference from a target
 * that is genuinely immune.
 *
 * This extracts the decision the patch adds - the "degraded" boolean in
 * glitch_sweep_push(), and the badge-text choice it drives in sweep_view_draw() -
 * literally from the patched sources, and checks it against the exact scenario
 * from the documented finding plus the full input space.
 *
 * ALT = pre-patch behaviour (badge reflects only user intent, s_auto).
 * NEU = patched behaviour (badge also reflects s_uart when fb_source is UART).
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef enum { GlitchFbPin = 0, GlitchFbUart = 1 } GlitchFeedbackSource;

/* --- scenes/glitch_scene_sweep.c, glitch_sweep_push() --- */
/* ALT: no degraded concept existed; badge only ever reflects s_auto. */
static const char* alt_badge(bool s_auto) {
    return s_auto ? "A" : NULL; /* NULL = badge not drawn */
}

/* NEU: literal copy of the patched expression passed to sweep_view_set_auto_degraded(). */
static bool neu_degraded(bool s_auto, GlitchFeedbackSource fb_source, bool s_uart) {
    return s_auto && fb_source == GlitchFbUart && !s_uart;
}

/* views/sweep_view.c, sweep_view_draw() - literal copy of the badge-text choice. */
static const char* neu_badge(bool auto_on, bool auto_degraded) {
    if(!auto_on) return NULL;
    return auto_degraded ? "A!" : "A";
}

static int checks = 0, failed = 0;

static void expect_bool(const char* label, bool got, bool want) {
    checks++;
    if(got != want) {
        failed++;
        printf("FAIL %s: got %d want %d\n", label, got, want);
    }
}

static void expect_str(const char* label, const char* got, const char* want) {
    checks++;
    bool ok = (got == NULL && want == NULL) || (got && want && strcmp(got, want) == 0);
    if(!ok) {
        failed++;
        printf("FAIL %s: got %s want %s\n", label, got ? got : "(null)", want ? want : "(null)");
    }
}

int main(void) {
    /* Scenario 1: exact sequence from the documented finding.
     * auto_hit on, fb_source UART, glitch_serial_start() fails at on_enter (s_uart=false) -
     * campaign runs several ticks with hit-rate 0%, then the user presses Right to restart,
     * and this time glitch_serial_start() succeeds (s_uart=true). */
    {
        bool s_auto = true;
        GlitchFeedbackSource fb = GlitchFbUart;
        bool s_uart = false; /* glitch_serial_start() failed in on_enter */

        /* ALT: identical badge "A" every tick, whether or not the channel is live - the
         * exact ambiguity the finding describes. */
        for(int tick = 0; tick < 5; tick++) {
            expect_str("scenario1/alt-badge/tick", alt_badge(s_auto), "A");
        }

        /* NEU: degraded across every tick of the dead campaign. */
        for(int tick = 0; tick < 5; tick++) {
            bool degraded = neu_degraded(s_auto, fb, s_uart);
            expect_bool("scenario1/degraded-while-disconnected", degraded, true);
            expect_str("scenario1/badge-while-disconnected", neu_badge(s_auto, degraded), "A!");
        }

        /* Right-key restart: glitch_serial_start() succeeds this time. */
        s_uart = true;
        bool degraded = neu_degraded(s_auto, fb, s_uart);
        expect_bool("scenario1/degraded-after-reconnect", degraded, false);
        expect_str("scenario1/badge-after-reconnect", neu_badge(s_auto, degraded), "A");
    }

    /* Scenario 2: full input-space truth table (2 x 2 x 2 = 8 combinations). */
    {
        struct {
            bool s_auto;
            GlitchFeedbackSource fb;
            bool s_uart;
            bool want_degraded;
        } cases[] = {
            {false, GlitchFbPin, false, false},
            {false, GlitchFbPin, true, false},
            {false, GlitchFbUart, false, false},
            {false, GlitchFbUart, true, false},
            {true, GlitchFbPin, false, false}, /* GPIO feedback: no connection concept, never degraded */
            {true, GlitchFbPin, true, false},
            {true, GlitchFbUart, false, true}, /* the one failure case */
            {true, GlitchFbUart, true, false},
        };
        for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            bool got = neu_degraded(cases[i].s_auto, cases[i].fb, cases[i].s_uart);
            char label[48];
            snprintf(label, sizeof(label), "scenario2/truth-table[%zu]", i);
            expect_bool(label, got, cases[i].want_degraded);

            /* auto_on (sweep_view_set_auto) is passed s_auto unchanged by the patch - badge is
             * never drawn at all when the user never asked for auto-hit, regardless of degraded. */
            const char* badge = neu_badge(cases[i].s_auto, got);
            if(!cases[i].s_auto) {
                char label2[48];
                snprintf(label2, sizeof(label2), "scenario2/badge-hidden[%zu]", i);
                expect_str(label2, badge, NULL);
            }
        }
    }

    /* Scenario 3: ALT vs NEU divergence count. They must differ in exactly the one state
     * where it matters (auto on, UART feedback, not connected) and agree everywhere else
     * auto-hit is even shown - confirms the fix is additive, not a behaviour change for the
     * working/healthy paths. */
    {
        int same = 0, diff = 0;
        bool auto_vals[2] = {false, true};
        GlitchFeedbackSource fb_vals[2] = {GlitchFbPin, GlitchFbUart};
        bool uart_vals[2] = {false, true};
        for(int a = 0; a < 2; a++)
            for(int f = 0; f < 2; f++)
                for(int u = 0; u < 2; u++) {
                    bool s_auto = auto_vals[a];
                    GlitchFeedbackSource fb = fb_vals[f];
                    bool s_uart = uart_vals[u];
                    const char* old_b = alt_badge(s_auto);
                    bool degraded = neu_degraded(s_auto, fb, s_uart);
                    const char* new_b = neu_badge(s_auto, degraded);
                    bool eq = (old_b == NULL && new_b == NULL) ||
                              (old_b && new_b && strcmp(old_b, new_b) == 0);
                    if(eq)
                        same++;
                    else
                        diff++;
                }
        /* Exactly one of the 8 combinations is the failure case (auto on, UART, not connected). */
        expect_bool("scenario3/diverging-states-count", diff == 1, true);
        expect_bool("scenario3/agreeing-states-count", same == 7, true);
    }

    if(failed == 0) {
        printf("%d/%d Pruefungen bestanden\n", checks, checks);
        printf("ALL CHECKS PASSED\n");
        return 0;
    } else {
        printf("%d/%d Pruefungen bestanden (%d FAILED)\n", checks - failed, checks, failed);
        return 1;
    }
}
