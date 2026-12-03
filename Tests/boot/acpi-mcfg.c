// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// rv_acpi_pci_window() on the host: the firmware's tables are the only source
// of the PCI configuration window boot_args carries, and a malformed table must
// be refused rather than read, so the cases are built here byte for byte.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "acpi.h"

#define SDT_HEADER 36
#define RSDP_V2_LENGTH 36
#define MCFG_HEADER (SDT_HEADER + 8)

static int failures;

static void check(const char *name, int ok)
{
    printf("acpi-mcfg: %s: %s\n", name, ok ? "ok" : "FAIL");
    if (!ok)
        failures++;
}

static void put_le(uint8_t *p, uint64_t value, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        p[i] = (uint8_t)(value >> (8 * i));
}

static void fix_checksum(uint8_t *table, uint32_t length, uint32_t at)
{
    uint8_t sum = 0;
    table[at] = 0;
    for (uint32_t i = 0; i < length; i++)
        sum = (uint8_t)(sum + table[i]);
    table[at] = (uint8_t)(0u - sum);
}

static void sdt(uint8_t *table, const char *sig, uint32_t length)
{
    memset(table, 0, length);
    memcpy(table, sig, 4);
    put_le(table + 4, length, 4);
    table[8] = 2;
    fix_checksum(table, length, 9);
}

static void mcfg_entry(uint8_t *p, uint64_t base, uint16_t segment, uint8_t start, uint8_t end)
{
    put_le(p, base, 8);
    put_le(p + 8, segment, 2);
    p[10] = start;
    p[11] = end;
}

// The header and the claimed length first, the checksum last (seal), so the
// allocations can be written in between without being wiped.
static uint32_t mcfg_open(uint8_t *table, uint32_t entries)
{
    uint32_t length = MCFG_HEADER + entries * 16u;
    sdt(table, "MCFG", length);
    fix_checksum(table, length, 9);
    return length;
}

// The two RSDP GUIDs in EFI_GUID byte order, plus one that must never match.
static const uint8_t guid_v2[16] = {0x71, 0xe8, 0x68, 0x88, 0xf1, 0xe4, 0xd3, 0x11,
                                    0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81};
static const uint8_t guid_v1[16] = {0x30, 0x2d, 0x9d, 0xeb, 0x88, 0x2d, 0xd3, 0x11,
                                    0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d};
static const uint8_t guid_other[16] = {0x30, 0x2d, 0x9d, 0xeb, 0x88, 0x2d, 0xd3, 0x11,
                                       0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4e};

static struct {
    uint8_t rsdp[RSDP_V2_LENGTH];
    uint8_t xsdt[SDT_HEADER + 4 * 8];
    uint8_t rsdt[SDT_HEADER + 4 * 4];
    uint8_t mcfg[512];
    uint8_t other[SDT_HEADER];
    struct {
        uint8_t guid[16];
        void *table;
    } ct[4];
    struct efi_system_table st;
} t;

static void rsdp_v2(const void *xsdt)
{
    memset(t.rsdp, 0, sizeof(t.rsdp));
    memcpy(t.rsdp, "RSD PTR ", 8);
    t.rsdp[15] = 2;
    put_le(t.rsdp + 20, RSDP_V2_LENGTH, 4);
    put_le(t.rsdp + 24, (uint64_t)(uintptr_t)xsdt, 8);
    fix_checksum(t.rsdp, 20, 8);
    fix_checksum(t.rsdp, RSDP_V2_LENGTH, 32);
}

static void rsdp_v1(const void *rsdt)
{
    memset(t.rsdp, 0, sizeof(t.rsdp));
    memcpy(t.rsdp, "RSD PTR ", 8);
    t.rsdp[15] = 0;
    put_le(t.rsdp + 16, (uint64_t)(uintptr_t)rsdt, 4);
    fix_checksum(t.rsdp, 20, 8);
}

static void xsdt_one(const void *sdt_addr)
{
    sdt(t.xsdt, "XSDT", SDT_HEADER + 8u);
    put_le(t.xsdt + SDT_HEADER, (uint64_t)(uintptr_t)sdt_addr, 8);
    fix_checksum(t.xsdt, SDT_HEADER + 8u, 9);
}

static void system_table(uint64_t entries)
{
    memset(&t.st, 0, sizeof(t.st));
    t.st.number_of_table_entries = entries;
    t.st.configuration_table = t.ct;
}

// want_found 0 means no window may be produced; otherwise the window must match
// base/start/end exactly.
static void expect(const char *name, int want_found, uint64_t base, uint32_t start, uint32_t end)
{
    struct rv_pci_window w = {0, 0, 0};
    int got = rv_acpi_pci_window(&t.st, &w);
    int ok = got == want_found;
    if (ok && got)
        ok = w.base == base && w.start_bus == start && w.end_bus == end;
    check(name, ok);
    if (ok && got)
        printf("acpi-mcfg: %s: base=0x%llx buses=%u-%u\n", name, (unsigned long long)w.base,
               w.start_bus, w.end_bus);
}

static void seal(uint8_t *table, uint32_t length)
{
    fix_checksum(table, length, 9);
}

int main(void)
{
    // A plain table that is not MCFG: the walk must skip it, not read it.
    sdt(t.other, "FACP", SDT_HEADER);
    memset(t.ct, 0, sizeof(t.ct));

    uint32_t len = mcfg_open(t.mcfg, 1);
    mcfg_entry(t.mcfg + MCFG_HEADER, 0xb0000000u, 0, 0, 255);
    seal(t.mcfg, len);
    xsdt_one(t.mcfg);
    rsdp_v2(t.xsdt);
    memcpy(t.ct[0].guid, guid_v2, 16);
    t.ct[0].table = t.rsdp;
    system_table(1);
    expect("ecam window", 1, 0xb0000000u, 0, 255);

    // Two allocations: XNU addresses segment 0, so it wins even when second.
    len = mcfg_open(t.mcfg, 2);
    mcfg_entry(t.mcfg + MCFG_HEADER, 0xc0000000u, 1, 0, 63);
    mcfg_entry(t.mcfg + MCFG_HEADER + 16, 0xb0000000u, 0, 0, 255);
    seal(t.mcfg, len);
    expect("segment 0 preferred", 1, 0xb0000000u, 0, 255);

    // A bus range that runs backwards is not usable.
    len = mcfg_open(t.mcfg, 1);
    mcfg_entry(t.mcfg + MCFG_HEADER, 0xb0000000u, 0, 255, 0);
    seal(t.mcfg, len);
    expect("inverted bus range refused", 0, 0, 0, 0);

    // A zero base names no window.
    len = mcfg_open(t.mcfg, 1);
    mcfg_entry(t.mcfg + MCFG_HEADER, 0, 0, 0, 255);
    seal(t.mcfg, len);
    expect("zero base refused", 0, 0, 0, 0);

    // One allocation short: the table's length hides the whole entry, so the
    // loader must not read it.
    len = mcfg_open(t.mcfg, 1);
    mcfg_entry(t.mcfg + MCFG_HEADER, 0xb0000000u, 0, 0, 255);
    put_le(t.mcfg + 4, MCFG_HEADER + 8u, 4);
    seal(t.mcfg, MCFG_HEADER + 8u);
    expect("truncated allocation refused", 0, 0, 0, 0);

    // A corrupt MCFG checksum is refused even though its fields are sane.
    len = mcfg_open(t.mcfg, 1);
    mcfg_entry(t.mcfg + MCFG_HEADER, 0xb0000000u, 0, 0, 255);
    seal(t.mcfg, len);
    t.mcfg[9] = (uint8_t)(t.mcfg[9] + 1);
    expect("bad mcfg checksum refused", 0, 0, 0, 0);

    // No MCFG anywhere: the XSDT points at a FACP.
    len = mcfg_open(t.mcfg, 1);
    mcfg_entry(t.mcfg + MCFG_HEADER, 0xb0000000u, 0, 0, 255);
    seal(t.mcfg, len);
    xsdt_one(t.other);
    rsdp_v2(t.xsdt);
    expect("no mcfg refused", 0, 0, 0, 0);

    // A corrupt RSDP checksum leaves no table to trust.
    xsdt_one(t.mcfg);
    rsdp_v2(t.xsdt);
    t.rsdp[8] = (uint8_t)(t.rsdp[8] + 1);
    expect("bad rsdp checksum refused", 0, 0, 0, 0);

    // Only a table under another GUID: it is not the RSDP.
    rsdp_v2(t.xsdt);
    memcpy(t.ct[0].guid, guid_other, 16);
    expect("unknown guid ignored", 0, 0, 0, 0);

    // The ACPI 1.0 entry: RSDT with 32-bit table addresses. The test binary is
    // linked -no-pie so those addresses fit the 32-bit field, as on firmware.
    rsdp_v1(t.rsdt);
    sdt(t.rsdt, "RSDT", SDT_HEADER + 4u);
    put_le(t.rsdt + SDT_HEADER, (uint64_t)(uintptr_t)t.mcfg, 4);
    fix_checksum(t.rsdt, SDT_HEADER + 4u, 9);
    memcpy(t.ct[0].guid, guid_v1, 16);
    t.ct[0].table = t.rsdp;
    expect("rsdt fallback", 1, 0xb0000000u, 0, 255);

    // No configuration table at all.
    system_table(0);
    expect("empty table refused", 0, 0, 0, 0);

    if (failures != 0) {
        printf("acpi-mcfg: %d failed\n", failures);
        return 1;
    }
    printf("acpi-mcfg: all cases passed\n");
    return 0;
}
