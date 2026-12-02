/* Host repro for the ProtoView base-Schrader TPMS decoder length-check
 * finding.
 *
 * Claim: protocols/tpms/schrader.c decode(), line
 *   if (numbits < 64) return false; -- comment: "Preamble + data." --
 * has the same two compounding defects already documented for
 * protocols/tpms/citroen.c, protocols/tpms/ford.c, protocols/tpms/renault.c,
 * protocols/tpms/schrader_eg53ma4.c and protocols/tpms/toyota.c -- plus a
 * third, independent slack that makes this variant weaker still:
 *
 *  1. Wrong magnitude: "64" is the *decoded* data-bit count (8 bytes,
 *     "if (decoded < 64) return false;" a few lines below), not the *raw*
 *     bitmap-bit count convert_from_line_code() actually consumes starting
 *     at the real decode offset. The payload is Manchester-coded ("01"/"10",
 *     two raw bits per decoded bit), so the real requirement is 8*8*2 (=128)
 *     raw bits, not 64 -- the same missing-factor-of-2 defect already found
 *     in citroen.c/ford.c/renault.c/schrader_eg53ma4.c (as opposed to
 *     toyota.c, where the factor was present but the base constant was
 *     stale).
 *  2. Wrong timing: exactly as in all five already-documented files, the
 *     check runs *before* bitmap_seek_bits() even looks for the sync
 *     pattern, so it only verifies the *total* "numbits" under the implicit
 *     assumption that the sync match is at offset 0. A late match is not
 *     caught by this check at all.
 *  3. Unlike every one of the five already-documented files, this
 *     pre-check does not even subtract anything for the sync/preamble
 *     length it is supposedly guarding ("numbits < 64", not e.g.
 *     "numbits - sync_len < 64"). The real decode start offset is
 *     sync-match-offset + 10 (the 18-bit sync_pattern below, of which the
 *     first 10 bits -- "the long pulse and the first 3 bits of sync" per
 *     the file's own comment -- are skipped before the Manchester payload
 *     begins). So even in the best possible case (sync match at offset 0),
 *     the real minimum requirement is 10 + 8*8*2 = 138 raw bits, not the
 *     64 this check demands. Scenario 1b below isolates this third defect
 *     on its own: a magnitude-only fix that still does not account for the
 *     10-bit skip is fooled even at offset 0.
 *
 * Independent confirmation in the same file: "info->pulses_count =
 * (off+8*8*2) - info->start_off;" a few lines below already uses the
 * correct factor 8*8*2 for the exact same quantity of raw bits -- the
 * pre-check well above it does not.
 *
 * Consequence: exactly as in the five already-documented TPMS findings,
 * decode_signal() in signal.c allocates the scratch bitmap passed to every
 * decoder with a bare malloc() (no memset), sized to a fixed 4096 bytes,
 * and passes that fixed byte size (not the real sampled "numbits") as the
 * length bound into convert_from_line_code() -- bitmap_get()/
 * bitmap_match_bits() only ever reject a bit position past "numbytes"
 * (the buffer's byte *capacity*), never past "numbits" (how many of those
 * bits were really sampled this call). Because this check is undersized,
 * evaluated at the wrong point, and (uniquely here) does not even subtract
 * the sync length, the base Schrader TPMS decode() can walk past the
 * genuinely sampled "numbits" bits into whatever the scratch buffer still
 * holds from an earlier call and still report a complete, CRC8-valid
 * 8-byte Schrader TPMS message (Tire ID/Pressure/Temperature) that is
 * partly NOT derived from the RF signal actually captured in this call.
 *
 * All bitmap primitives, convert_from_line_code() and crc8() below are
 * transcribed verbatim from antirez/protoview commit
 * fd2f6edd43cb813c37a7d912c7dd88f9732d298f (signal.c, crc.c,
 * protocols/tpms/schrader.c). The only changes: FURI_LOG_E() calls and
 * ProtoViewFieldSet handling are stubbed out (no Flipper framework on the
 * host), and the decoded raw[8] bytes plus the symbol count are returned
 * to the caller via out-parameters so the test can inspect them. ALT keeps
 * the original (buggy) check; MID applies the magnitude fix only (64->128
 * raw bits), but still pre-seek and without subtracting the sync length;
 * NEU applies the actual fix (relocated post-seek, at the real decode
 * offset, with the correct magnitude). Every other line of decode() logic
 * -- sync search, Manchester extraction, CRC8 -- is identical across all
 * three. In every scenario below, the full Manchester-encoded 8-byte
 * stream is written into the backing buffer regardless of "numbits" --
 * exactly like the real 4096-byte scratch buffer, whose bytes beyond the
 * genuinely sampled bits are never cleared, "numbits" is just an integer
 * parameter describing how much of that buffer was really sampled this
 * call, not a bound any of the bitmap/line-code primitives above actually
 * enforce.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>

/* ======================= Verbatim from signal.c ======================= */

void bitmap_set(uint8_t *b, uint32_t blen, uint32_t bitpos, bool val) {
    uint32_t byte = bitpos/8;
    uint32_t bit = 7-(bitpos&7);
    if (byte >= blen) return;
    if (val)
        b[byte] |= 1<<bit;
    else
        b[byte] &= ~(1<<bit);
}

bool bitmap_get(uint8_t *b, uint32_t blen, uint32_t bitpos) {
    uint32_t byte = bitpos/8;
    uint32_t bit = 7-(bitpos&7);
    if (byte >= blen) return 0;
    return (b[byte] & (1<<bit)) != 0;
}

bool bitmap_match_bits(uint8_t *b, uint32_t blen, uint32_t bitpos, const char *bits) {
    for (size_t j = 0; bits[j]; j++) {
        bool expected = (bits[j] == '1') ? true : false;
        if (bitmap_get(b,blen,bitpos+j) != expected) return false;
    }
    return true;
}

#define BITMAP_SEEK_NOT_FOUND UINT32_MAX

uint32_t bitmap_seek_bits(uint8_t *b, uint32_t blen, uint32_t startpos, uint32_t maxbits, const char *bits) {
    uint32_t endpos = startpos+blen*8;
    uint32_t end2 = startpos+maxbits;
    if (end2 < endpos) endpos = end2;
    for (uint32_t j = startpos; j < endpos; j++)
        if (bitmap_match_bits(b,blen,j,bits)) return j;
    return BITMAP_SEEK_NOT_FOUND;
}

uint32_t convert_from_line_code(uint8_t *buf, uint64_t buflen, uint8_t *bits, uint32_t len, uint32_t off, const char *zero_pattern, const char *one_pattern)
{
    uint32_t decoded = 0;
    len *= 8;
    while(off < len) {
        bool bitval;
        if (bitmap_match_bits(bits,len,off,zero_pattern)) {
            bitval = false;
            off += strlen(zero_pattern);
        } else if (bitmap_match_bits(bits,len,off,one_pattern)) {
            bitval = true;
            off += strlen(one_pattern);
        } else {
            break;
        }
        bitmap_set(buf,buflen,decoded++,bitval);
        if (decoded/8 == buflen) break;
    }
    return decoded;
}

/* ========================= Verbatim from crc.c ========================= */

uint8_t crc8(const uint8_t *data, size_t len, uint8_t init, uint8_t poly)
{
    uint8_t crc = init;
    size_t i, j;
    for (i = 0; i < len; i++) {
        crc ^= data[i];
        for (j = 0; j < 8; j++) {
            if ((crc & 0x80) != 0)
                crc = (uint8_t)((crc << 1) ^ poly);
            else
                crc <<= 1;
        }
    }
    return crc;
}

/* ============== Transcribed from protocols/tpms/schrader.c ============= */
/* Note: exactly as in the real decode_signal() call site in signal.c, every
 * call here passes "numbytes" (the scratch buffer's *byte* capacity, fixed
 * at 4096 bytes in the real app) as the "blen"/"len" argument to
 * bitmap_get/bitmap_seek_bits/convert_from_line_code -- NOT "numbits" (the
 * number of actually-sampled bits). This is the real decoder's own design,
 * reproduced faithfully here. */

typedef enum { CHECK_ORIGINAL, CHECK_MAGNITUDE_ONLY, CHECK_FIXED } CheckMode;

static bool decode_core(uint8_t *bits, uint32_t numbytes, uint32_t numbits,
                         CheckMode mode, uint8_t *out_raw, uint32_t *out_decoded)
{
    if (mode == CHECK_ORIGINAL) {
        /* ALT: the real upstream line. "64" is the decoded-data-bit count
         * (8 bytes), not the 8*8*2=128 raw bits actually consumed, and
         * does not subtract anything for the 18-bit sync_pattern either --
         * evaluated before the sync offset is known. */
        if (numbits < 64) return false;
    } else if (mode == CHECK_MAGNITUDE_ONLY) {
        /* MID: the most natural "obvious" partial fix -- corrects the
         * magnitude to the real 8*8*2 (=128) raw bits, but is still
         * evaluated before bitmap_seek_bits(), so it implicitly assumes
         * the sync match is at offset 0 (and still ignores the mandatory
         * 10-bit post-match skip). */
        if (numbits < 8*8*2) return false;
    }
    /* CHECK_FIXED (NEU) does no pre-seek check at all here -- its check
     * runs below, after the real offset is known. */

    const char *sync_pattern = "1111010101" "01011010";
    uint64_t off = bitmap_seek_bits(bits,numbytes,0,numbits,sync_pattern);
    if (off == BITMAP_SEEK_NOT_FOUND) return false;

    off += 10; /* Skip just the long pulse and the first 3 bits of sync, so
                  that we have the first byte of data with the sync nibble
                  0011 = 0x3. */

    if (mode == CHECK_FIXED) {
        /* NEU: the actual fix. Checked *after* the seek, using the real
         * decode start offset "off", with the corrected raw-bit magnitude
         * (8*8*2, two raw bits per Manchester-coded decoded bit). */
        if (off + 8*8*2 > numbits) return false;
    }

    uint8_t raw[8];
    uint32_t decoded =
        convert_from_line_code(raw,sizeof(raw),bits,numbytes,off,
            "01","10"); /* Manchester code. */

    if (decoded < 64) return false; /* Require the full 8 bytes. */

    raw[0] |= 0xf0; // Fix the preamble nibble for checksum computation.
    uint8_t cksum = crc8(raw,sizeof(raw)-1,0xf0,0x7);
    if (cksum != raw[7]) return false;

    memcpy(out_raw,raw,8);
    *out_decoded = decoded;
    return true;
}

static bool decode_ALT(uint8_t *bits, uint32_t numbytes, uint32_t numbits, uint8_t *out_raw, uint32_t *out_decoded) {
    return decode_core(bits,numbytes,numbits,CHECK_ORIGINAL,out_raw,out_decoded);
}
static bool decode_MID(uint8_t *bits, uint32_t numbytes, uint32_t numbits, uint8_t *out_raw, uint32_t *out_decoded) {
    return decode_core(bits,numbytes,numbits,CHECK_MAGNITUDE_ONLY,out_raw,out_decoded);
}
static bool decode_NEU(uint8_t *bits, uint32_t numbytes, uint32_t numbits, uint8_t *out_raw, uint32_t *out_decoded) {
    return decode_core(bits,numbytes,numbits,CHECK_FIXED,out_raw,out_decoded);
}

/* ============================== Test harness ============================== */

/* Manchester-encode "nbytes" bytes of "data" (MSB-first per byte, matching
 * bitmap_get/bitmap_set's bit numbering) into "outbits" starting at bit
 * offset "outoff", using the file's own rule: 1 -> "10", 0 -> "01" (the
 * exact inverse of convert_from_line_code(buf,...,"01","10")). */
static void manchester_encode(const uint8_t *data, int nbytes,
                               uint8_t *outbits, uint32_t outbuflen, uint32_t outoff)
{
    for (int k = 0; k < nbytes*8; k++) {
        bool bit = bitmap_get((uint8_t*)data,nbytes,k);
        uint32_t pos = outoff + k*2;
        if (bit) {
            bitmap_set(outbits,outbuflen,pos+0,true);
            bitmap_set(outbits,outbuflen,pos+1,false);
        } else {
            bitmap_set(outbits,outbuflen,pos+0,false);
            bitmap_set(outbits,outbuflen,pos+1,true);
        }
    }
}

static void write_sync(uint8_t *bits, uint32_t buflen, uint32_t pos) {
    const char *sync_pattern = "1111010101" "01011010";
    for (size_t j = 0; sync_pattern[j]; j++)
        bitmap_set(bits,buflen,pos+j,sync_pattern[j]=='1');
}

static int checks_passed = 0, checks_total = 0;
#define CHECK(cond, desc) do { \
    checks_total++; \
    if (cond) { checks_passed++; printf("[PASS] %s\n", desc); } \
    else printf("[FAIL] %s\n", desc); \
} while(0)

int main(void) {
    const uint32_t numbytes = 128; /* 1024 bits scratch, plenty for every scenario below. */

    /* "Message A": the genuine captured message, as it goes out on the
     * wire. raw[0]'s top nibble is forced to 0x3 here because it overlaps,
     * in bit-space, with the last 4 Manchester symbol-pairs of
     * sync_pattern itself ("01011010" decodes to 0,0,1,1 = 0x3, exactly
     * the "sync nibble 0011 = 0x3" the file's own comment describes) --
     * this is what makes writing sync_pattern first and then the
     * Manchester-encoded message over the same bit range below
     * consistent. decode() then unconditionally ORs raw[0] with 0xf0
     * before the checksum (discarding whatever nibble was really
     * received), so "A_expected" below -- not "A" itself -- is what a
     * successful decode() call actually returns. */
    uint8_t A[8] = {0x30,0x07,0xAB,0xCD,0xEF,100,80,0};
    {
        uint8_t tmp[8];
        memcpy(tmp, A, 8);
        tmp[0] |= 0xf0;
        A[7] = crc8(tmp,7,0xf0,0x7);
    }
    uint8_t A_expected[8];
    memcpy(A_expected, A, 8);
    A_expected[0] |= 0xf0;

    /* "Hybrid": bytes 0..4 are A's real bytes (raw[0] spare/sync nibble,
     * raw[1..4] the full, genuine Tire ID); bytes 5..6 (Pressure,
     * Temperature -- the two displayed metrics besides Tire ID) are a
     * distinct, clearly-marked "contamination" payload (0xDE/0xAD)
     * representing unrelated data left over in the scratch buffer from a
     * previous decode_signal() call; byte 7 solved so the *hybrid* still
     * passes the CRC8 check -- exactly the dangerous case: contaminated
     * data that still looks like a well-formed, checksum-valid message. */
    uint8_t hybrid[8];
    memcpy(hybrid, A, 5);
    hybrid[5] = 0xDE;
    hybrid[6] = 0xAD;
    {
        uint8_t tmp[8];
        memcpy(tmp, hybrid, 8);
        tmp[0] |= 0xf0;
        hybrid[7] = crc8(tmp,7,0xf0,0x7);
    }
    uint8_t hybrid_expected[8];
    memcpy(hybrid_expected, hybrid, 8);
    hybrid_expected[0] |= 0xf0;
    CHECK(memcmp(hybrid, A, 8) != 0, "setup: hybrid message differs from real message A");

    uint8_t hybrid_stream[16] = {0};
    manchester_encode(hybrid, 8, hybrid_stream, sizeof(hybrid_stream), 0); /* 128 bits */
    uint8_t pureA_stream[16] = {0};
    manchester_encode(A, 8, pureA_stream, sizeof(pureA_stream), 0); /* 128 bits */

    /* --- Scenario 1: sync match at offset 0 (the common case), only 5 of
     * the 8 bytes (80 of the 128 Manchester raw bits) are really sampled;
     * the remaining 3 bytes (48 raw bits, containing the 0xDE/0xAD marker
     * and the derived CRC byte) sit in the backing buffer exactly as stale
     * scratch memory would -- the buffer holds the full 128-bit stream
     * regardless, "numbits" alone says how much of it was genuinely
     * sampled this call. ALT's check only compares the *total* numbits
     * against 64 *decoded* bits (should be 128 *raw* bits after a 10-bit
     * skip), so it wrongly lets this through; MID (magnitude corrected to
     * 128, still pre-seek) correctly rejects here since numbits=90 is
     * genuinely below 128. */
    {
        uint8_t bits[128] = {0};
        write_sync(bits, numbytes, 0);
        for (int b = 0; b < 128; b++)
            bitmap_set(bits,numbytes,10+b, bitmap_get(hybrid_stream,16,b));
        uint32_t numbits = 10 + 80; /* = 90: only 5 of 8 bytes are "real" */

        printf("\n=== Scenario 1: off=0, truncated after byte 5 (numbits=%u) ===\n", numbits);

        uint8_t rawALT[8] = {0}; uint32_t decALT = 0;
        bool okALT = decode_ALT(bits, numbytes, numbits, rawALT, &decALT);
        printf("ALT raw: %02x %02x %02x %02x %02x %02x %02x %02x\n",
            rawALT[0],rawALT[1],rawALT[2],rawALT[3],rawALT[4],rawALT[5],rawALT[6],rawALT[7]);
        CHECK(okALT == true, "ALT (buggy check) reports a successful 8-byte decode from a 90-bit capture");
        CHECK(decALT == 64, "ALT decoded exactly 64 bits (the full 8-byte message)");
        CHECK(memcmp(rawALT, hybrid_expected, 8) == 0,
              "ALT's reported message matches the full hybrid, including the contamination -- proves it decoded bits that were never marked as sampled");
        CHECK(rawALT[5] == 0xDE && rawALT[6] == 0xAD,
              "ALT's Pressure/Temperature bytes (raw[5],raw[6]) are exactly the 0xDE/0xAD marker -- proves they came from beyond numbits, not from the captured RF signal");
        CHECK(memcmp(rawALT+1, A+1, 4) == 0,
              "ALT's Tire ID bytes (raw[1..4]) still match the real capture A -- contamination is localized to the Pressure/Temperature tail, as expected");

        uint8_t rawMID[8] = {0}; uint32_t decMID = 0;
        bool okMID = decode_MID(bits, numbytes, numbits, rawMID, &decMID);
        CHECK(okMID == false,
              "MID (magnitude-only fix) correctly rejects this offset-0 case");

        uint8_t rawNEU[8] = {0}; uint32_t decNEU = 0;
        bool okNEU = decode_NEU(bits, numbytes, numbits, rawNEU, &decNEU);
        CHECK(okNEU == false,
              "NEU (actual fix) correctly rejects the same 90-bit truncated capture");
    }

    /* --- Scenario 1b: isolates defect 3 on its own (the missing
     * sync-length subtraction). Sync match still at offset 0, but numbits
     * is now set to exactly MID's own bare threshold (128) -- which MID
     * treats as sufficient since "numbits < 128" is false -- even though
     * the real decode only starts at off=10, so 10+128=138 raw bits are
     * actually required. Only 118 of the needed 128 post-skip raw bits
     * are covered by this numbits value; the backing buffer still holds
     * the full hybrid stream regardless (same contamination as
     * scenario 1), so MID is fooled into accepting it anyway. */
    {
        uint8_t bits[128] = {0};
        write_sync(bits, numbytes, 0);
        for (int b = 0; b < 128; b++)
            bitmap_set(bits,numbytes,10+b, bitmap_get(hybrid_stream,16,b));
        uint32_t numbits = 8*8*2; /* = 128: passes MID's bare magnitude check,
                                     although only 118 raw bits remain after
                                     the real decode offset off=10. */

        printf("\n=== Scenario 1b: off=0, numbits=%u (exactly MID's bare threshold) ===\n", numbits);

        uint8_t rawMID[8] = {0}; uint32_t decMID = 0;
        bool okMID = decode_MID(bits, numbytes, numbits, rawMID, &decMID);
        CHECK(okMID == true,
              "MID WRONGLY accepts: bare numbits=128 passes 'numbits < 128', although convert_from_line_code() needs 128 raw bits starting at off=10, i.e. up to bit 138, not 128");
        CHECK(memcmp(rawMID, hybrid_expected, 8) == 0,
              "MID's accepted result is the full contaminated hybrid message, 0xDE/0xAD marker included");

        uint8_t rawNEU[8] = {0}; uint32_t decNEU = 0;
        bool okNEU = decode_NEU(bits, numbytes, numbits, rawNEU, &decNEU);
        CHECK(okNEU == false,
              "NEU correctly rejects: off(10)+128=138 > numbits(128)");
    }

    /* --- Scenario 2: sync match found late (off=250), same 5-real/3-stale
     * byte split as scenario 1. numbits is large enough that even MID's
     * corrected-magnitude-but-still-pre-seek check passes (it only looks
     * at the *total* numbits, not at where the match actually landed) --
     * proving that fixing the magnitude alone is still not enough without
     * also fixing the timing. Only NEU, which re-checks after the seek
     * using the real offset, catches this. */
    {
        uint8_t bits[128] = {0};
        /* bits[0,250) left at 0 -- sync_pattern contains a run of 1s, so it
         * cannot match anywhere in an all-zero prefix, meaning the first
         * real match is at 250. */
        write_sync(bits, numbytes, 250);
        for (int b = 0; b < 128; b++)
            bitmap_set(bits,numbytes,250+10+b, bitmap_get(hybrid_stream,16,b));
        uint32_t numbits = 250 + 10 + 80; /* = 340: only 5 of 8 bytes are "real" */

        printf("\n=== Scenario 2: off=250 (late match), truncated after byte 5 (numbits=%u) ===\n", numbits);

        uint8_t rawALT[8] = {0}; uint32_t decALT = 0;
        bool okALT = decode_ALT(bits, numbytes, numbits, rawALT, &decALT);
        CHECK(okALT == true, "ALT (buggy check) also succeeds here (expected -- same bug as scenario 1)");
        CHECK(memcmp(rawALT, hybrid_expected, 8) == 0, "ALT's result is the full contaminated hybrid here too");

        uint8_t rawMID[8] = {0}; uint32_t decMID = 0;
        bool okMID = decode_MID(bits, numbytes, numbits, rawMID, &decMID);
        CHECK(okMID == true,
              "MID (magnitude fix, still pre-seek) WRONGLY accepts: numbits=340 >= 128 looks sufficient overall, but 250 of those bits are before the late sync match at off=260, not after it");
        CHECK(memcmp(rawMID, hybrid_expected, 8) == 0,
              "MID's result is the full contaminated hybrid too -- fixing the magnitude alone does not prevent cross-contamination");
        CHECK(rawMID[5] == 0xDE && rawMID[6] == 0xAD,
              "MID's contaminated bytes are exactly the 0xDE/0xAD marker (raw[6] feeds the displayed Temperature) -- confirms it read past numbits exactly like ALT");

        uint8_t rawNEU[8] = {0}; uint32_t decNEU = 0;
        bool okNEU = decode_NEU(bits, numbytes, numbits, rawNEU, &decNEU);
        CHECK(okNEU == false,
              "NEU (actual fix) correctly rejects: off(250+10)+128=388 > numbits(340)");
    }

    /* --- Scenario 3: genuine, fully-captured message (numbits covers the
     * whole sync+128-bit message, nothing borrowed from beyond numbits).
     * Confirms the fix does not regress the legitimate case: ALT, MID and
     * NEU must all accept it and decode message A exactly. */
    {
        uint8_t bits[128] = {0};
        write_sync(bits, numbytes, 0);
        for (int b = 0; b < 128; b++)
            bitmap_set(bits,numbytes,10+b, bitmap_get(pureA_stream,16,b));
        uint32_t numbits = 10 + 128; /* = 138: the whole message was really sampled */

        printf("\n=== Scenario 3: genuine full capture (numbits=%u), no regression check ===\n", numbits);

        uint8_t rawALT[8] = {0}; uint32_t decALT = 0;
        bool okALT = decode_ALT(bits, numbytes, numbits, rawALT, &decALT);
        CHECK(okALT == true && decALT == 64 && memcmp(rawALT,A_expected,8) == 0,
              "ALT decodes the genuine full capture correctly");

        uint8_t rawMID[8] = {0}; uint32_t decMID = 0;
        bool okMID = decode_MID(bits, numbytes, numbits, rawMID, &decMID);
        CHECK(okMID == true && decMID == 64 && memcmp(rawMID,A_expected,8) == 0,
              "MID decodes the genuine full capture correctly (no regression)");

        uint8_t rawNEU[8] = {0}; uint32_t decNEU = 0;
        bool okNEU = decode_NEU(bits, numbytes, numbits, rawNEU, &decNEU);
        CHECK(okNEU == true && decNEU == 64 && memcmp(rawNEU,A_expected,8) == 0,
              "NEU decodes the same genuine full capture correctly (no regression)");
    }

    /* --- Scenario 4: grossly insufficient capture (not even enough bits
     * for the 18-bit sync_pattern itself to be found within numbits).
     * Confirms all three variants reject it. */
    {
        uint8_t bits[128] = {0};
        write_sync(bits, numbytes, 0);
        uint32_t numbits = 4; /* less than strlen(sync_pattern)=18 */

        printf("\n=== Scenario 4: grossly short capture (numbits=%u), all must reject ===\n", numbits);
        uint8_t rawALT[8] = {0}; uint32_t decALT = 0;
        CHECK(decode_ALT(bits, numbytes, numbits, rawALT, &decALT) == false, "ALT rejects a grossly short capture");
        uint8_t rawMID[8] = {0}; uint32_t decMID = 0;
        CHECK(decode_MID(bits, numbytes, numbits, rawMID, &decMID) == false, "MID rejects a grossly short capture");
        uint8_t rawNEU[8] = {0}; uint32_t decNEU = 0;
        CHECK(decode_NEU(bits, numbytes, numbits, rawNEU, &decNEU) == false, "NEU rejects a grossly short capture");
    }

    printf("\n%d/%d checks passed\n", checks_passed, checks_total);
    if (checks_passed != checks_total) { printf("SOME CHECKS FAILED\n"); return 1; }
    printf("ALL CHECKS PASSED\n");
    return 0;
}
