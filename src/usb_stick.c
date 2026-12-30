// A tiny read-only FAT32 USB stick with external.xml, and the boot log as BOOTLOG.BIN.
//
// The Game menu that PS3HEN installs looks for /dev_usb000/external.xml. When the
// PS3 reads that file, the XMB is up and loading the Game menu. Nothing is stored:
// every sector is made up when it is read.
#include "app.h"
#include <string.h>
#include "tusb.h"

#define SECTOR            512u
#define DISK_SECTORS      1050624u  // 513 MB, so that it is a valid FAT32 volume
#define PART_START        2048u
#define PART_SECTORS      (DISK_SECTORS - PART_START)
#define SECTORS_PER_CLUST 8u
#define RESERVED_SECTORS  32u
#define FAT_SECTORS       1024u
#define FAT1_START        (PART_START + RESERVED_SECTORS)
#define FAT2_START        (FAT1_START + FAT_SECTORS)
#define DATA_START        (FAT2_START + FAT_SECTORS)
#define CLUSTERS          ((PART_START + PART_SECTORS - DATA_START) / SECTORS_PER_CLUST)
#define ROOT_CLUSTER      2u
#define XML_CLUSTER       1000u     // Far from the folder, so reading ahead can't reach it
#define LOG_CLUSTER       2000u
#define LOG_CLUSTERS      (BOOT_LOG_SIZE / (SECTORS_PER_CLUST * SECTOR))
#define CLUSTER_LBA(c)    (DATA_START + ((c) - 2u) * SECTORS_PER_CLUST)

_Static_assert(CLUSTERS >= 65525u, "too few clusters for FAT32");
_Static_assert((CLUSTERS + 2u) * 4u <= FAT_SECTORS * SECTOR, "FAT too small");

// An empty menu, so nothing extra shows up on the XMB
static const char external_xml[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
    "<XMBML version=\"1.0\">\r\n"
    "\t<View id=\"external\">\r\n"
    "\t\t<Items>\r\n"
    "\t\t</Items>\r\n"
    "\t</View>\r\n"
    "</XMBML>\r\n";
#define XML_SIZE (sizeof(external_xml) - 1)

typedef enum { AREA_BOOT, AREA_FAT, AREA_ROOT, AREA_XML, AREA_OTHER, AREA_LOG, AREA_COUNT } stick_area_t;

volatile bool stick_xml_was_read = false;
static bool area_logged[AREA_COUNT];

static void put16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t* p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

static void make_mbr(uint8_t* s) {
    put32(s + 440, 0x48334E41);
    uint8_t* e = s + 446;
    e[1] = 0xFE; e[2] = 0xFF; e[3] = 0xFF;
    e[4] = 0x0C;                            // FAT32 with LBA
    e[5] = 0xFE; e[6] = 0xFF; e[7] = 0xFF;
    put32(e + 8, PART_START);
    put32(e + 12, PART_SECTORS);
    s[510] = 0x55; s[511] = 0xAA;
}

static void make_boot_sector(uint8_t* s) {
    s[0] = 0xEB; s[1] = 0x58; s[2] = 0x90;
    memcpy(s + 3, "MSDOS5.0", 8);
    put16(s + 11, SECTOR);
    s[13] = SECTORS_PER_CLUST;
    put16(s + 14, RESERVED_SECTORS);
    s[16] = 2;                              // Two FATs
    s[21] = 0xF8;
    put16(s + 24, 63);
    put16(s + 26, 255);
    put32(s + 28, PART_START);
    put32(s + 32, PART_SECTORS);
    put32(s + 36, FAT_SECTORS);
    put32(s + 44, ROOT_CLUSTER);
    put16(s + 48, 1);                       // FSInfo sector
    put16(s + 50, 6);                       // Backup boot sector
    s[64] = 0x80;
    s[66] = 0x29;
    put32(s + 67, 0x20260101);
    memcpy(s + 71, "AUTOHEN    ", 11);
    memcpy(s + 82, "FAT32   ", 8);
    s[510] = 0x55; s[511] = 0xAA;
}

static void make_fsinfo(uint8_t* s) {
    put32(s, 0x41615252);
    put32(s + 484, 0x61417272);
    put32(s + 488, CLUSTERS - 2 - LOG_CLUSTERS);           // Free clusters
    put32(s + 492, 3);
    put32(s + 508, 0xAA550000);
}

static void make_fat(uint8_t* s, uint32_t index) {
    static const struct { uint32_t cluster, value; } entries[] = {
        { 0, 0x0FFFFFF8 }, { 1, 0x0FFFFFFF }, { ROOT_CLUSTER, 0x0FFFFFFF }, { XML_CLUSTER, 0x0FFFFFFF },
    };
    for (unsigned i = 0; i < TU_ARRAY_SIZE(entries); i++) {
        if (entries[i].cluster / (SECTOR / 4) == index)
            put32(s + (entries[i].cluster % (SECTOR / 4)) * 4, entries[i].value);
    }
    for (uint32_t c = LOG_CLUSTER; c < LOG_CLUSTER + LOG_CLUSTERS; c++) {
        if (c / (SECTOR / 4) == index)
            put32(s + (c % (SECTOR / 4)) * 4, c + 1 < LOG_CLUSTER + LOG_CLUSTERS ? c + 1 : 0x0FFFFFFF);
    }
}

static void make_root(uint8_t* s) {
    static const uint8_t short_name[] = "EXTERNALXML";
    static const uint8_t name_pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    const uint16_t date = ((2026 - 1980) << 9) | (1 << 5) | 1;

    // Volume label
    memcpy(s, "AUTOHEN    ", 11);
    s[11] = 0x08;
    put16(s + 24, date);

    // Long name, which keeps "external.xml" in lower case
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + short_name[i]);
    uint8_t* e = s + 32;
    e[0] = 0x41; e[11] = 0x0F; e[13] = sum;
    const char* name = "external.xml";      // 12 characters and the closing zero
    for (int i = 0; i < 13; i++) put16(e + name_pos[i], (uint8_t)name[i]);

    // The file
    e = s + 64;
    memcpy(e, short_name, 11);
    e[11] = 0x21;                           // Read-only, archive
    put16(e + 16, date); put16(e + 18, date); put16(e + 24, date);
    put16(e + 20, XML_CLUSTER >> 16);
    put16(e + 26, XML_CLUSTER & 0xFFFF);
    put32(e + 28, XML_SIZE);

    // The boot log
    e = s + 96;
    memcpy(e, "BOOTLOG BIN", 11);
    e[11] = 0x21;
    put16(e + 16, date); put16(e + 18, date); put16(e + 24, date);
    put16(e + 26, LOG_CLUSTER);
    put32(e + 28, BOOT_LOG_SIZE);
}

static stick_area_t make_sector(uint32_t lba, uint8_t* s) {
    memset(s, 0, SECTOR);
    if (lba == 0) { make_mbr(s); return AREA_BOOT; }
    if (lba < PART_START) return AREA_OTHER;
    if (lba < FAT1_START) {
        uint32_t r = lba - PART_START;
        if (r == 0 || r == 6) make_boot_sector(s);
        else if (r == 1 || r == 7) make_fsinfo(s);
        return AREA_BOOT;
    }
    if (lba < DATA_START) { make_fat(s, (lba - FAT1_START) % FAT_SECTORS); return AREA_FAT; }
    if (lba == CLUSTER_LBA(ROOT_CLUSTER)) make_root(s);
    if (lba < CLUSTER_LBA(ROOT_CLUSTER + 1)) return AREA_ROOT;
    if (lba == CLUSTER_LBA(XML_CLUSTER)) { memcpy(s, external_xml, XML_SIZE); return AREA_XML; }
    if (lba >= CLUSTER_LBA(LOG_CLUSTER) && lba < CLUSTER_LBA(LOG_CLUSTER + LOG_CLUSTERS)) {
        memcpy(s, boot_log_data() + (lba - CLUSTER_LBA(LOG_CLUSTER)) * SECTOR, SECTOR);
        return AREA_LOG;
    }
    return AREA_OTHER;
}

// ====================================================================
// TinyUSB mass storage callbacks
// ====================================================================
void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]) {
    (void) lun;
    memcpy(vendor_id, "RP2040  ", 8);
    memcpy(product_id, "AutoHEN         ", 16);
    memcpy(product_rev, "1.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) { (void) lun; return true; }
bool tud_msc_is_writable_cb(uint8_t lun) { (void) lun; return false; }

void tud_msc_capacity_cb(uint8_t lun, uint32_t* block_count, uint16_t* block_size) {
    (void) lun;
    *block_count = DISK_SECTORS;
    *block_size = SECTOR;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
    (void) lun;
    static uint8_t sector[SECTOR];
    lba += offset / SECTOR;
    offset %= SECTOR;
    if (lba >= DISK_SECTORS) return -1;

    stick_area_t area = make_sector(lba, sector);
    uint32_t len = TU_MIN(bufsize, SECTOR - offset);
    memcpy(buffer, sector + offset, len);

    if (!area_logged[area]) {
        area_logged[area] = true;
        boot_log_add(LOG_STICK_READ, area, 0, lba);
    }
    if (area == AREA_XML && !stick_xml_was_read) {
        stick_xml_was_read = true;
        boot_log_add(LOG_STICK_XML, 0, 0, lba);
    }
    return (int32_t)len;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
    (void) offset; (void) buffer; (void) bufsize;
    boot_log_add(LOG_STICK_WRITE, 0, 0, lba);
    tud_msc_set_sense(lun, SCSI_SENSE_DATA_PROTECT, 0x27, 0x00);
    return -1;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void* buffer, uint16_t bufsize) {
    (void) scsi_cmd; (void) buffer; (void) bufsize;
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
    return -1;
}
