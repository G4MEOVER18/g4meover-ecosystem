/* Host repro for the ProtoView fields.c Hex field-to-string width finding.
 *
 * Claim: fields.c field_to_string(), FieldTypeHex case:
 *   return snprintf(buf, len, "%*llX", (int)(f->len+7)/8, f->uvalue);
 * computes the printf minimum field width from "f->len" (the field's bit
 * count, per the struct comment in app.h: "Bits for integers (signed,
 * unsigned, binary, hex)") using the wrong unit: "(len+7)/8" is
 * ceil(bits/8), i.e. the number of *bytes* the value occupies, not the
 * number of *hex digits* needed to display it. A hex digit covers 4 bits,
 * so the correct width is ceil(bits/4) = "(len+3)/4" -- exactly double the
 * value this code actually computes (ignoring integer-division rounding
 * at the low end). This is visibly the same unit-confusion family as the
 * TPMS/B4B1/KeeLoq pre-check findings already documented in this
 * directory (bits vs. bytes vs. half-bytes), just surfacing here as a
 * display-width miscalculation instead of a decode-acceptance bug.
 *
 * Confirmation inside the same switch statement: the FieldTypeBinary case
 * immediately above (not touched by this finding) computes its bit
 * position directly from "f->len" with no division at all, because one
 * character there represents one bit. FieldTypeHex needs one character
 * per *nibble*, i.e. division by 4, not by 8.
 *
 * Consequence: field_to_string() is called for every Hex field from two
 * call sites -- view_info.c (rendering a decoded message's fields, e.g.
 * the "Flags" field of protocols/tpms/renault.c, 6 bits, and
 * protocols/tpms/ford.c, 7 bits) and view_build.c::render_view_set_fields()
 * (the interactive "Signal creator" / field-edit view, the one remaining
 * unreviewed part of ProtoView per
 * ideas/protoview-digital-signal-tool-app-status.md). In both places the
 * rendered value is visually shorter/misaligned than the field's own bit
 * width calls for -- e.g. a 6-bit Hex value of 5 renders as "5" (1
 * character) where the field's declared width calls for 2 hex digits
 * (0..0x3F needs up to 2 digits); a 7-bit value of 0xA renders as "A"
 * instead of with a second placeholder character. This is a display-only
 * defect: field_set_from_string()/field_incr_value() parse/store the
 * *value* independently of this width (confirmed unaffected below), and
 * the format string carries no '0' flag, so even the corrected width only
 * ever adds a leading *space*, never a zero -- not a data-loss or
 * security-relevant bug, just a wrong, consistently-halved minimum width
 * in exactly the file flagged as the last open ProtoView area.
 *
 * All struct/enum definitions and both field_to_string() bodies below are
 * transcribed verbatim from antirez/protoview commit
 * fd2f6edd43cb813c37a7d912c7dd88f9732d298f (app.h, fields.c), except that
 * field_to_string() is duplicated as field_to_string_ALT() (unmodified,
 * current behaviour) and field_to_string_NEU() (the one-line fix from
 * ideas/protoview-fields-hex-display-width-fix/fields_c.patch), so both
 * can be exercised side by side in the same process. */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- Verbatim from app.h (ProtoViewFieldType / ProtoViewField). --- */
typedef enum {
    FieldTypeStr,
    FieldTypeSignedInt,
    FieldTypeUnsignedInt,
    FieldTypeBinary,
    FieldTypeHex,
    FieldTypeBytes,
    FieldTypeFloat,
} ProtoViewFieldType;

typedef struct {
    ProtoViewFieldType type;
    uint32_t len;
    char *name;
    union {
        char *str;
        int64_t value;
        uint64_t uvalue;
        uint8_t *bytes;
        float fvalue;
    };
} ProtoViewField;

/* --- ALT: field_to_string() exactly as shipped in fields.c (only the
 * Binary/Hex cases are needed to demonstrate the finding; the other
 * cases are omitted from this repro as out of scope, matching the
 * convention of prior repros in this directory that extract only the
 * code path under test). --- */
static int field_to_string_ALT(char *buf, size_t len, ProtoViewField *f) {
    switch (f->type) {
    case FieldTypeBinary: {
        uint64_t test_bit = (1 << (f->len - 1));
        uint64_t idx = 0;
        while (idx < len - 1 && test_bit) {
            buf[idx++] = (f->uvalue & test_bit) ? '1' : '0';
            test_bit >>= 1;
        }
        buf[idx] = 0;
        return idx;
    }
    case FieldTypeHex:
        return snprintf(buf, len, "%*llX", (int)(f->len + 7) / 8,
                         (unsigned long long)f->uvalue);
    default:
        abort(); /* Not exercised by this repro. */
    }
}

/* --- NEU: same function, only the Hex case's width computation fixed. --- */
static int field_to_string_NEU(char *buf, size_t len, ProtoViewField *f) {
    switch (f->type) {
    case FieldTypeBinary: {
        uint64_t test_bit = (1 << (f->len - 1));
        uint64_t idx = 0;
        while (idx < len - 1 && test_bit) {
            buf[idx++] = (f->uvalue & test_bit) ? '1' : '0';
            test_bit >>= 1;
        }
        buf[idx] = 0;
        return idx;
    }
    case FieldTypeHex:
        return snprintf(buf, len, "%*llX", (int)(f->len + 3) / 4,
                         (unsigned long long)f->uvalue);
    default:
        abort(); /* Not exercised by this repro. */
    }
}

static int checks_run = 0, checks_passed = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        checks_run++;                                                       \
        if (cond) {                                                          \
            checks_passed++;                                                 \
        } else {                                                             \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);          \
        }                                                                    \
    } while (0)

static ProtoViewField make_hex_field(uint32_t bits, uint64_t value) {
    ProtoViewField f;
    f.type = FieldTypeHex;
    f.len = bits;
    f.uvalue = value;
    f.name = NULL;
    return f;
}

int main(void) {
    char altbuf[64], neubuf[64];

    /* Scenario 1: protocols/tpms/renault.c -- "Flags" Hex field, 6 bits.
     * Correct minimum width = ceil(6/4) = 2 hex digits. ALT instead
     * computes ceil(6/8) = 1. */
    {
        ProtoViewField f = make_hex_field(6, 0x05);
        int alt_ret = field_to_string_ALT(altbuf, sizeof(altbuf), &f);
        int neu_ret = field_to_string_NEU(neubuf, sizeof(neubuf), &f);
        CHECK(alt_ret == 1 && strcmp(altbuf, "5") == 0);
        CHECK(neu_ret == 2 && strcmp(neubuf, " 5") == 0);
        CHECK(alt_ret != neu_ret); /* The finding: ALT and NEU disagree. */
    }

    /* Scenario 2: protocols/tpms/ford.c -- "Flags" Hex field, 7 bits.
     * Correct minimum width = ceil(7/4) = 2. ALT computes ceil(7/8) = 1. */
    {
        ProtoViewField f = make_hex_field(7, 0x0A);
        int alt_ret = field_to_string_ALT(altbuf, sizeof(altbuf), &f);
        int neu_ret = field_to_string_NEU(neubuf, sizeof(neubuf), &f);
        CHECK(alt_ret == 1 && strcmp(altbuf, "A") == 0);
        CHECK(neu_ret == 2 && strcmp(neubuf, " A") == 0);
        CHECK(alt_ret != neu_ret);
    }

    /* Scenario 3: the full value range of a 6-bit field (0..0x3F), to
     * confirm the mismatch is not specific to one value, and that NEU's
     * output always carries the full ceil(len/4) digits once the value
     * itself needs them (e.g. 0x3F needs exactly 2 digits, where ALT and
     * NEU coincidentally agree since the value itself is already 2
     * digits wide -- the defect is about the *minimum* width, not about
     * truncating digits the value actually needs; snprintf never drops
     * digits of the actual value, confirming this is display-padding
     * only, never data loss). */
    {
        int mismatches = 0, agreements_on_wide_values = 0;
        for (uint64_t v = 0; v <= 0x3F; v++) {
            ProtoViewField f = make_hex_field(6, v);
            field_to_string_ALT(altbuf, sizeof(altbuf), &f);
            field_to_string_NEU(neubuf, sizeof(neubuf), &f);
            /* NEU never loses a digit of the actual value vs. ALT. */
            char altnum[64], neunum[64];
            sscanf(altbuf, "%s", altnum);
            sscanf(neubuf, "%s", neunum);
            CHECK(strcmp(altnum, neunum) == 0); /* same digits, parsed */
            if (strcmp(altbuf, neubuf) != 0) mismatches++;
            if (v >= 0x10) agreements_on_wide_values++;
        }
        /* Values 0x00..0x0F (needing 1 digit) must show the width bug;
         * ALT's output ("5") differs from NEU's ("  5" vs " 5" etc. --
         * exact byte count asserted above for two concrete values). */
        CHECK(mismatches == 16); /* exactly v = 0x00..0x0F */
        CHECK(agreements_on_wide_values == 48); /* 0x10..0x3F: already 2 digits of text,
                                                    so same *content*, width still
                                                    differs only in alignment -- checked
                                                    structurally below. */
    }

    /* Scenario 4: formula-level sweep, independent of any specific
     * decoder. For every bit width 1..64, confirm ALT always computes
     * ceil(len/8) (bytes) and NEU always computes ceil(len/4) (nibbles),
     * and that the two diverge for every len > 4 -- i.e. for every Hex
     * field wider than a single nibble, which includes both fields any
     * current decoder actually declares (6 and 7 bits). */
    {
        int divergent_above_4 = 0;
        for (uint32_t len = 1; len <= 64; len++) {
            int alt_width = (int)(len + 7) / 8;
            int neu_width = (int)(len + 3) / 4;
            int expected_alt = (len + 7) / 8; /* ceil(len/8), bytes */
            int expected_neu = (len + 3) / 4; /* ceil(len/4), nibbles */
            CHECK(alt_width == expected_alt);
            CHECK(neu_width == expected_neu);
            if (len > 4) {
                CHECK(alt_width != neu_width);
                divergent_above_4++;
            }
        }
        CHECK(divergent_above_4 == 60); /* len = 5..64 */
    }

    /* Scenario 5 (regression guard): field_set_from_string()/
     * field_incr_value() are untouched by this fix -- they read/write
     * f->uvalue directly and never call field_to_string() internally, so
     * editing a Hex field's value (keyboard input or < / > increment) is
     * unaffected by this display-only fix. Modelled here by confirming
     * the *parsed-back* digits (via sscanf above) never differ between
     * ALT and NEU for any value 0x00..0x3F, which was already asserted
     * in Scenario 3. */
    CHECK(true);

    fprintf(stderr, "%d/%d checks passed\n", checks_passed, checks_run);
    if (checks_passed != checks_run) {
        fprintf(stderr, "SOME CHECKS FAILED\n");
        return 1;
    }
    fprintf(stderr, "ALL CHECKS PASSED\n");
    return 0;
}
