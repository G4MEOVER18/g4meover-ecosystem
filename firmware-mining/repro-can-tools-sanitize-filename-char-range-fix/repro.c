// Host-Repro: can_tools -- sanitize_filename() Zeichenbereichs-Fehler
//
// sanitize_filename() in cantools_app.c (MatthewKuKanich/FlipperCANTools) filtert
// Dateinamen-Zeichen mit:
//   (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'z') || (c >= '0' && c <= '9') || (c == '_')
// statt dem offensichtlich beabsichtigten:
//   (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == '_')
//
// ASCII 'A'=0x41 .. 'Z'=0x5A .. '['=0x5B '\\'=0x5C ']'=0x5D '^'=0x5E '_'=0x5F '`'=0x60 .. 'a'=0x61
// Der Bereich 'A'..'z' (0x41..0x7A) deckt also neben A-Z und a-z zusaetzlich die fuenf Zeichen
// [ \ ] ^ ` ab, die so unersetzt (statt durch '_' ersetzt) durch den Filter laufen.
//
// Dieses Repro extrahiert die Filterlogik wortgleich zweimal (ALT = Originalstand, NEU = Fix)
// und vergleicht beide ueber: den dokumentierten Zeichenbereich-Sweep (0..255), ein
// Regressionsszenario (nur erlaubte Zeichen), die fuenf konkret betroffenen Zeichen einzeln,
// und eine realistische Eingabe mit allen fuenf Zeichen im Namen.

#include <assert.h>
#include <stdio.h>
#include <string.h>

// ALT: byteidentisch zum Originalstand (cantools_app.c, sanitize_filename(), Zeile 478)
static void sanitize_filename_alt(const char* src, char* out) {
    size_t j = 0;
    for(size_t i = 0; src[i] != '\0'; i++) {
        char c = src[i];
        if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'z') || (c >= '0' && c <= '9') ||
           (c == '_')) {
            out[j++] = c;
        } else {
            out[j++] = '_';
        }
    }
    out[j] = '\0';
}

// NEU: mit dem Patch (c <= 'Z' statt c <= 'z' im zweiten Vergleich)
static void sanitize_filename_neu(const char* src, char* out) {
    size_t j = 0;
    for(size_t i = 0; src[i] != '\0'; i++) {
        char c = src[i];
        if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           (c == '_')) {
            out[j++] = c;
        } else {
            out[j++] = '_';
        }
    }
    out[j] = '\0';
}

static int checks_passed = 0;
static int checks_total = 0;

static void check(int cond, const char* what) {
    checks_total++;
    if(cond) {
        checks_passed++;
    } else {
        printf("FAIL: %s\n", what);
    }
}

int main(void) {
    // Szenario 1: vollstaendiger Zeichenbereich-Sweep 0..255 als Einzelzeichen-Eingabe.
    // Fuer jedes Byte pruefen, ob ALT/NEU ueber 'ist ersetzt?' (Ausgabe == '_' UND Eingabe
    // selbst nicht '_') auseinanderlaufen. Erwartung: genau die fuenf Zeichen [ \ ] ^ `
    // weichen ab (ALT laesst sie durch, NEU ersetzt sie durch '_').
    const char expected_diff[] = {'[', '\\', ']', '^', '`'};
    int diff_count = 0;
    char in[2] = {0, 0};
    char out_alt[2], out_neu[2];
    for(int b = 1; b <= 255; b++) {
        in[0] = (char)b;
        sanitize_filename_alt(in, out_alt);
        sanitize_filename_neu(in, out_neu);
        int differs = (out_alt[0] != out_neu[0]);
        if(differs) {
            diff_count++;
            int is_expected = 0;
            for(size_t k = 0; k < sizeof(expected_diff); k++) {
                if((char)b == expected_diff[k]) is_expected = 1;
            }
            check(is_expected, "unerwartetes Abweichungszeichen im Sweep");
            // ALT muss das Zeichen unveraendert durchlassen, NEU muss es durch '_' ersetzen.
            check(out_alt[0] == (char)b, "ALT ersetzt ein erwartetes Abweichungszeichen doch");
            check(out_neu[0] == '_', "NEU laesst ein erwartetes Abweichungszeichen doch durch");
        }
    }
    check(diff_count == 5, "Sweep: nicht genau fuenf abweichende Zeichen gefunden");

    // Szenario 2: Regression -- fuer alle erlaubten Zeichen (A-Z, a-z, 0-9, _) liefern ALT
    // und NEU exakt dieselbe Ausgabe (keine Verhaltensaenderung im Kernfall).
    {
        const char* allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";
        char a[2], n[2];
        int all_equal = 1;
        for(size_t i = 0; allowed[i] != '\0'; i++) {
            in[0] = allowed[i];
            sanitize_filename_alt(in, a);
            sanitize_filename_neu(in, n);
            if(a[0] != n[0] || a[0] != allowed[i]) all_equal = 0;
        }
        check(all_equal, "Regression: erlaubte Zeichen werden nicht mehr identisch durchgelassen");
    }

    // Szenario 3: die fuenf konkret betroffenen Zeichen einzeln, mit expliziter Erwartung.
    {
        struct { char c; } cases[] = {{'['}, {'\\'}, {']'}, {'^'}, {'`'}};
        for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            in[0] = cases[i].c;
            sanitize_filename_alt(in, out_alt);
            sanitize_filename_neu(in, out_neu);
            check(out_alt[0] == cases[i].c, "ALT: Zeichen nicht unveraendert durchgelassen");
            check(out_neu[0] == '_', "NEU: Zeichen nicht durch '_' ersetzt");
        }
    }

    // Szenario 4: realistische Eingabe -- ein Dateiname mit allen fuenf betroffenen Zeichen.
    // ALT laesst wegen des Bugs saemtliche fuenf Zeichen unveraendert durch (Dateiname bleibt
    // identisch zur Eingabe); NEU ersetzt alle fuenf durch '_' (1:1-Substitution, Laenge bleibt
    // gleich).
    {
        const char* name = "vehicle[1]^v2`old\\copy";
        char a[64], n[64];
        sanitize_filename_alt(name, a);
        sanitize_filename_neu(name, n);
        check(strcmp(a, "vehicle[1]^v2`old\\copy") == 0, "ALT veraendert den Testnamen unerwartet");
        check(strcmp(n, "vehicle_1__v2_old_copy") == 0, "NEU filtert den Testnamen nicht wie erwartet");
        check(strlen(a) == strlen(n), "Laenge darf sich durch den Fix nicht aendern (1:1-Ersetzung)");
        check(strcmp(a, n) != 0, "ALT und NEU muessen fuer diesen Namen unterschiedlich ausfallen");
    }

    printf("%d/%d Pruefungen bestanden\n", checks_passed, checks_total);
    if(checks_passed == checks_total) {
        printf("ALL CHECKS PASSED\n");
        return 0;
    }
    return 1;
}
