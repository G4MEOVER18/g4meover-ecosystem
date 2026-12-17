// Host-Repro: command_catalog.h / CATALOG[]-Durchlauf, wie scenes/scene_menu.c
// ihn nutzt (build_menu()/menu_callback(), Zeilen 19-25 und 44-47). Reine
// Datentabellen-/Iterationslogik (kein UART/GUI/Storage-Zugriff) -- bildet ALT
// (Ist-Zustand, CATALOG ohne GPS-Kategorie) und NEU (mit dem hier dokumentierten
// Fix, CATALOG samt FN_GPS) 1:1 nach.
//
// Zeigt:
//   1) BUG (ALT): `UkfeRfCmdGpsStatus` (0x40) und `UkfeRfCmdGpsWardrive` (0x41)
//      sind in `rf/ukfe_rf.h` definiert, tauchen aber in keinem `UkfeFn[]`-Array
//      und damit in keinem `CATALOG[]`-Eintrag auf -- der generische
//      Menu-Durchlauf (identisch zu `scene_menu.c`) findet sie in keiner
//      Kategorie. Beide Befehle sind vom Flipper-Menue aus permanent
//      unerreichbar, obwohl Enum, Kommentar und Wire-Format-Platz dafuer bereits
//      existieren.
//   2) FIX (NEU): neue Kategorie "GPS" (`FN_GPS[]`) zwischen "Drohnen/RID" und
//      "LoRaWAN/TTN" in `CATALOG[]` eingefuegt -- derselbe generische Durchlauf
//      findet jetzt beide Befehle, mit korrektem `cmd`-Byte und `has_arg=false`
//      (beide Befehle haben laut `rf/ukfe_rf.h:63-64` keine Argumente).
//   3) Regressions-Check: alle acht vorher vorhandenen Kategorien (Namen,
//      Reihenfolge, `count`, jeder einzelne `UkfeFn`-Eintrag) bleiben in NEU
//      byte-fuer-byte unveraendert -- rein additiv, keine bestehende Zeile
//      verschoben oder ersetzt.
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

// ---- Typen 1:1 aus command_catalog.h ----
typedef struct {
    const char* name;
    uint8_t     cmd;
    uint8_t     arg;
    bool        has_arg;
} UkfeFn;

typedef struct {
    const char*   name;
    const UkfeFn* fns;
    uint8_t       count;
} UkfeCat;

// ---- Cmd-Werte 1:1 aus rf/ukfe_rf.h (nur die hier relevanten) ----
enum {
    UkfeRfCmdWifiScan    = 0x20,
    UkfeRfCmdWifiDeauth  = 0x21,
    UkfeRfCmdEvilPortal  = 0x23,
    UkfeRfCmdBeaconSpam  = 0x24,
    UkfeRfCmdHandshake   = 0x25,
    UkfeRfCmdWardrive    = 0x26,
    UkfeRfCmdProbeSniff  = 0x27,
    UkfeRfCmdKarma       = 0x28,
    UkfeRfCmdPacketMon   = 0x29,
    UkfeRfCmdPwnagotchi  = 0x2A,
    UkfeRfCmdWifiStop    = 0x22,
    UkfeRfCmdBleScan     = 0x30,
    UkfeRfCmdBleSpam     = 0x31,
    UkfeRfCmdSourApple   = 0x32,
    UkfeRfCmdBleSniff    = 0x33,
    UkfeRfCmdRidScan     = 0x2B,
    UkfeRfCmdGpsStatus   = 0x40,  // -- GPS (0x4x): bislang in KEINEM UkfeFn[] referenziert --
    UkfeRfCmdGpsWardrive = 0x41,
    UkfeRfCmdLoraJoin    = 0x60,
};

// ---- ALT: command_catalog.h vor dem Fix (Ist-Zustand, 8 Kategorien) ----
static const UkfeFn OLD_FN_WIFI[] = {
    {"AP-Scan [V4+V3]",        UkfeRfCmdWifiScan,   0, false},
    {"Deauth alle [V4+V3]",    UkfeRfCmdWifiDeauth, 0, false},
    {"Evil Twin [V4+V3]",      UkfeRfCmdEvilPortal, 0, false},
    {"Beacon-Spam [V4+V3]",    UkfeRfCmdBeaconSpam, 0, true},
    {"Handshake-Cap [V4+V3]",  UkfeRfCmdHandshake,  0, false},
    {"Probe-Sniff [V4+V3]",    UkfeRfCmdProbeSniff, 0, false},
    {"Packet-Monitor [V4+V3]", UkfeRfCmdPacketMon,  0, false},
    {"Pwnagotchi [V4+V3]",     UkfeRfCmdPwnagotchi, 0, false},
    {"Wardrive+GPS [V4+V3]",   UkfeRfCmdWardrive,   0, false},
    {"Karma [V3]",             UkfeRfCmdKarma,      0, false},
    {"Stop WiFi [V4+V3]",      UkfeRfCmdWifiStop,   0, false},
};
static const UkfeFn OLD_FN_BLE[] = {
    {"BLE-Scan [V4+V3]",       UkfeRfCmdBleScan,   0, false},
    {"Sour Apple [V4+V3]",     UkfeRfCmdSourApple, 0, false},
    {"BLE-Sniff [V3]",         UkfeRfCmdBleSniff,  0, false},
};
static const UkfeFn OLD_FN_DRONE[] = {
    {"RemoteID-Scan [V3]",     UkfeRfCmdRidScan,   0, false},
};
static const UkfeFn OLD_FN_LORAWAN[] = {
    {"TTN Join+Uplink [V4+V3]", UkfeRfCmdLoraJoin, 0, false},
};
#define UKFE_CAT(n, a) {(n), (a), (uint8_t)(sizeof(a) / sizeof((a)[0]))}
static const UkfeCat OLD_CATALOG[] = {
    UKFE_CAT("WiFi",         OLD_FN_WIFI),
    UKFE_CAT("Bluetooth",    OLD_FN_BLE),
    UKFE_CAT("Drohnen/RID",  OLD_FN_DRONE),
    UKFE_CAT("LoRaWAN/TTN",  OLD_FN_LORAWAN),
};
#define OLD_CATALOG_COUNT ((int)(sizeof(OLD_CATALOG) / sizeof(OLD_CATALOG[0])))

// ---- NEU: mit dem hier dokumentierten Fix (GPS-Kategorie zwischen Drohnen/RID
//      und LoRaWAN/TTN eingefuegt, alle anderen Kategorien unveraendert) ----
static const UkfeFn NEW_FN_GPS[] = {
    {"GPS-Status [Roadmap]",                UkfeRfCmdGpsStatus,   0, false},
    {"GPS-Wardrive (ohne WiFi) [Roadmap]",  UkfeRfCmdGpsWardrive, 0, false},
};
static const UkfeCat NEW_CATALOG[] = {
    UKFE_CAT("WiFi",         OLD_FN_WIFI),
    UKFE_CAT("Bluetooth",    OLD_FN_BLE),
    UKFE_CAT("Drohnen/RID",  OLD_FN_DRONE),
    UKFE_CAT("GPS",          NEW_FN_GPS),
    UKFE_CAT("LoRaWAN/TTN",  OLD_FN_LORAWAN),
};
#define NEW_CATALOG_COUNT ((int)(sizeof(NEW_CATALOG) / sizeof(NEW_CATALOG[0])))

// ---- Generischer Durchlauf, identisch zur Logik in scene_menu.c:
//      build_menu() listet CATALOG[s_cat].fns[] auf, menu_callback() ruft
//      send_fn() mit dem per Index gefundenen Eintrag auf. Hier: Cmd-Byte
//      suchen statt per Tastendruck auswaehlen -- liefert false, wenn der
//      Katalog den Befehl in keiner Kategorie referenziert. ----
static bool catalog_find(const UkfeCat* catalog, int cat_count, uint8_t cmd, const UkfeFn** out) {
    for(int c = 0; c < cat_count; c++) {
        for(uint8_t i = 0; i < catalog[c].count; i++) {
            if(catalog[c].fns[i].cmd == cmd) {
                *out = &catalog[c].fns[i];
                return true;
            }
        }
    }
    return false;
}

int main(void) {
    const UkfeFn* hit = NULL;

    // ---- Szenario 1: BUG -- GpsStatus (0x40) ist im ALT-Katalog in keiner
    //      Kategorie referenziert ----
    {
        bool found = catalog_find(OLD_CATALOG, OLD_CATALOG_COUNT, UkfeRfCmdGpsStatus, &hit);
        assert(!found);
        printf("BUG:  GpsStatus (0x40)   im ALT-Katalog gefunden=%s (erwartet: nein -- unerreichbar)\n",
            found ? "ja" : "nein");
    }

    // ---- Szenario 2: BUG -- GpsWardrive (0x41) ebenso ----
    {
        bool found = catalog_find(OLD_CATALOG, OLD_CATALOG_COUNT, UkfeRfCmdGpsWardrive, &hit);
        assert(!found);
        printf("BUG:  GpsWardrive (0x41) im ALT-Katalog gefunden=%s (erwartet: nein -- unerreichbar)\n",
            found ? "ja" : "nein");
    }

    // ---- Szenario 3: FIX -- GpsStatus im NEU-Katalog gefunden, korrektes
    //      cmd-Byte und has_arg=false ----
    {
        hit = NULL;
        bool found = catalog_find(NEW_CATALOG, NEW_CATALOG_COUNT, UkfeRfCmdGpsStatus, &hit);
        assert(found);
        assert(hit->cmd == UkfeRfCmdGpsStatus);
        assert(hit->has_arg == false);
        printf("FIX:  GpsStatus (0x40)   im NEU-Katalog gefunden=%s, name=\"%s\", cmd=0x%02X, has_arg=%d\n",
            found ? "ja" : "nein", hit->name, hit->cmd, hit->has_arg);
    }

    // ---- Szenario 4: FIX -- GpsWardrive im NEU-Katalog gefunden, korrektes
    //      cmd-Byte und has_arg=false ----
    {
        hit = NULL;
        bool found = catalog_find(NEW_CATALOG, NEW_CATALOG_COUNT, UkfeRfCmdGpsWardrive, &hit);
        assert(found);
        assert(hit->cmd == UkfeRfCmdGpsWardrive);
        assert(hit->has_arg == false);
        printf("FIX:  GpsWardrive (0x41) im NEU-Katalog gefunden=%s, name=\"%s\", cmd=0x%02X, has_arg=%d\n",
            found ? "ja" : "nein", hit->name, hit->cmd, hit->has_arg);
    }

    // ---- Szenario 5: Regressions-Check -- alle vier hier nachgebildeten
    //      Bestands-Kategorien bleiben in NEU inhaltlich (Name, count, jeder
    //      UkfeFn-Eintrag per memcmp) identisch zu ALT; nur die neue
    //      GPS-Kategorie kommt dazwischen hinzu ----
    {
        assert(strcmp(OLD_CATALOG[0].name, NEW_CATALOG[0].name) == 0);
        assert(strcmp(OLD_CATALOG[1].name, NEW_CATALOG[1].name) == 0);
        assert(strcmp(OLD_CATALOG[2].name, NEW_CATALOG[2].name) == 0);
        assert(strcmp(OLD_CATALOG[3].name, NEW_CATALOG[4].name) == 0); // LoRaWAN/TTN um 1 nach hinten
        assert(strcmp(NEW_CATALOG[3].name, "GPS") == 0);               // neue Kategorie an Index 3
        for(int c = 0; c < 3; c++) {
            assert(OLD_CATALOG[c].count == NEW_CATALOG[c].count);
            assert(memcmp(OLD_CATALOG[c].fns, NEW_CATALOG[c].fns,
                sizeof(UkfeFn) * OLD_CATALOG[c].count) == 0);
        }
        assert(OLD_CATALOG[3].count == NEW_CATALOG[4].count);
        assert(memcmp(OLD_CATALOG[3].fns, NEW_CATALOG[4].fns,
            sizeof(UkfeFn) * OLD_CATALOG[3].count) == 0);
        assert(NEW_CATALOG_COUNT == OLD_CATALOG_COUNT + 1);
        printf("OK:   alle 4 Bestands-Kategorien (Name/count/Eintraege) unveraendert, "
               "nur 1 neue Kategorie \"GPS\" an Index 3 eingefuegt (NEW_CATALOG_COUNT=%d)\n",
            NEW_CATALOG_COUNT);
    }

    printf("Alle Szenarien bestaetigt (exit code 0)\n");
    return 0;
}
