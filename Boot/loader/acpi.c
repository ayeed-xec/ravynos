// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// S04: x86_64 XNU reaches PCI configuration space only through the ECAM window
// the firmware describes in ACPI's MCFG table; boot_args carries it in
// pciConfigSpaceBaseAddress/StartBusNumber/EndBusNumber. The loader also
// calibrates the TSC against a timer the firmware describes: the ACPI PM timer
// from the FADT, or the HPET. The tables are found through the UEFI
// configuration table, the way UEFI 2.10 (4.6) describes, and every structure
// is checksummed and bounds-checked before it is read.

#include "acpi.h"

#include "efi.h"

#define RV_RSDP_SIGNATURE "RSD PTR "
#define RV_MCFG_SIGNATURE "MCFG"

// ACPI 2.0+ RSDP, 8868e871-e4f1-11d3-bc22-0080c73c8881, as the little-endian
// byte order EFI_GUID uses.
static const uint8_t rv_rsdp_v2_guid[16] = {0x71, 0xe8, 0x68, 0x88, 0xf1, 0xe4, 0xd3, 0x11,
                                            0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81};
// ACPI 1.0 RSDP, eb9d2d30-2d88-11d3-9a16-0090273fc14d (RSDT, 32-bit entries).
static const uint8_t rv_rsdp_v1_guid[16] = {0x30, 0x2d, 0x9d, 0xeb, 0x88, 0x2d, 0xd3, 0x11,
                                            0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d};

struct rv_efi_config_table {
    uint8_t guid[16];
    void *table;
};

struct rv_rsdp {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt;
    uint32_t length;
    uint64_t xsdt;
    uint8_t extended_checksum;
    uint8_t reserved[3];
};

struct rv_sdt {
    char signature[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
};

struct rv_mcfg_allocation {
    uint64_t base;
    uint16_t segment;
    uint8_t start_bus;
    uint8_t end_bus;
    uint32_t reserved;
};

// A malformed table must not make the loader walk past its own memory, so the
// length a table claims is capped rather than trusted.
#define RV_SDT_MAX_LENGTH (1u << 20)
// sizeof() would round the RSDP up to the struct's 8-byte alignment; the table
// on the wire is exactly 36 bytes (ACPI 6.5, 5.2.5.3).
#define RV_RSDP_V2_LENGTH 36u

static int rv_bytes_eq(const uint8_t *a, const uint8_t *b, uint64_t n)
{
    for (uint64_t i = 0; i < n; i++) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

// Table entries are naturally aligned, but a table is untrusted input, so the
// small reads go through bytes rather than through a misaligned load.
static uint64_t rv_load_le(const uint8_t *p, uint32_t n)
{
    uint64_t value = 0;
    for (uint32_t i = 0; i < n; i++)
        value |= (uint64_t)p[i] << (8 * i);
    return value;
}

static int rv_checksum_ok(const void *table, uint32_t length)
{
    const uint8_t *p = (const uint8_t *)table;
    uint8_t sum = 0;
    for (uint32_t i = 0; i < length; i++)
        sum = (uint8_t)(sum + p[i]);
    return sum == 0;
}

static int rv_sdt_ok(const struct rv_sdt *sdt)
{
    if (sdt == 0 || sdt->length < sizeof(struct rv_sdt) || sdt->length > RV_SDT_MAX_LENGTH)
        return 0;
    return rv_checksum_ok(sdt, sdt->length);
}

static int rv_signature_eq(const char *sig, const char *want, uint64_t n)
{
    return rv_bytes_eq((const uint8_t *)sig, (const uint8_t *)want, n);
}

static int rv_rsdp_ok(const struct rv_rsdp *rsdp)
{
    if (rsdp == 0 || !rv_signature_eq(rsdp->signature, RV_RSDP_SIGNATURE, 8))
        return 0;
    if (!rv_checksum_ok(rsdp, 20))
        return 0;
    if (rsdp->revision < 2)
        return 1;
    if (rsdp->length < RV_RSDP_V2_LENGTH)
        return 0;
    return rv_checksum_ok(rsdp, rsdp->length);
}

static const struct rv_rsdp *rv_find_rsdp(const struct efi_system_table *st)
{
    const struct rv_efi_config_table *ct;
    const struct rv_rsdp *v1 = 0;

    if (st == 0 || st->number_of_table_entries == 0 || st->configuration_table == 0)
        return 0;
    ct = (const struct rv_efi_config_table *)st->configuration_table;
    for (uint64_t i = 0; i < st->number_of_table_entries; i++) {
        const struct rv_rsdp *rsdp = (const struct rv_rsdp *)ct[i].table;
        if (rsdp == 0)
            continue;
        if (rv_bytes_eq(ct[i].guid, rv_rsdp_v2_guid, 16)) {
            if (rv_rsdp_ok(rsdp) && rsdp->revision >= 2)
                return rsdp;
        }
        else if (rv_bytes_eq(ct[i].guid, rv_rsdp_v1_guid, 16) && v1 == 0) {
            if (rv_rsdp_ok(rsdp))
                v1 = rsdp;
        }
    }
    return v1;
}

int rv_acpi_present(const struct efi_system_table *st)
{
    return rv_find_rsdp(st) != 0;
}

// Read one MCFG allocation, preferring segment group 0: XNU addresses segment 0
// through this window alone.
static int rv_mcfg_window(const struct rv_sdt *mcfg, struct rv_pci_window *out)
{
    const uint8_t *p = (const uint8_t *)mcfg;
    struct rv_pci_window first = {0, 0, 0};
    int have_first = 0;
    uint64_t off = sizeof(struct rv_sdt) + sizeof(uint64_t); // reserved

    if (mcfg->length < off)
        return 0;
    while (off + sizeof(struct rv_mcfg_allocation) <= mcfg->length) {
        const uint8_t *a = p + off;
        uint64_t base = rv_load_le(a, 8);
        uint16_t segment = (uint16_t)rv_load_le(a + 8, 2);
        uint32_t start = a[10];
        uint32_t end = a[11];
        if (base != 0 && start <= end) {
            struct rv_pci_window w = {base, start, end};
            if (segment == 0) {
                *out = w;
                return 1;
            }
            if (!have_first) {
                first = w;
                have_first = 1;
            }
        }
        off += sizeof(struct rv_mcfg_allocation);
    }
    if (have_first) {
        *out = first;
        return 1;
    }
    return 0;
}

// Find a table by signature through the XSDT (64-bit entries) or, when the
// firmware has only an ACPI 1.0 root, the RSDT (32-bit entries). The table is
// checksummed and its claimed length capped before a caller reads it.
static const struct rv_sdt *rv_find_in_root(uint64_t addr, uint32_t stride, uint64_t count,
                                            const char *signature)
{
    const uint8_t *table = (const uint8_t *)(uintptr_t)addr;

    if (addr == 0)
        return 0;
    for (uint64_t i = 0; i < count; i++) {
        uint64_t sdt_addr = rv_load_le(table + i * stride, stride);
        const struct rv_sdt *sdt;
        if (sdt_addr == 0)
            continue;
        sdt = (const struct rv_sdt *)(uintptr_t)sdt_addr;
        if (!rv_signature_eq(sdt->signature, signature, 4) || !rv_sdt_ok(sdt))
            continue;
        return sdt;
    }
    return 0;
}

static const struct rv_sdt *rv_acpi_table(const struct efi_system_table *st, const char *signature)
{
    const struct rv_rsdp *rsdp = rv_find_rsdp(st);
    const struct rv_sdt *root;

    if (rsdp == 0)
        return 0;
    if (rsdp->revision >= 2 && rsdp->xsdt != 0) {
        root = (const struct rv_sdt *)(uintptr_t)rsdp->xsdt;
        if (rv_sdt_ok(root))
            return rv_find_in_root(rsdp->xsdt + sizeof(struct rv_sdt), 8,
                                   (root->length - sizeof(struct rv_sdt)) / 8, signature);
    }
    if (rsdp->rsdt == 0)
        return 0;
    root = (const struct rv_sdt *)(uintptr_t)rsdp->rsdt;
    if (!rv_sdt_ok(root))
        return 0;
    return rv_find_in_root(rsdp->rsdt + sizeof(struct rv_sdt), 4,
                           (root->length - sizeof(struct rv_sdt)) / 4, signature);
}

int rv_acpi_pci_window(const struct efi_system_table *st, struct rv_pci_window *out)
{
    const struct rv_sdt *mcfg;

    if (out == 0)
        return 0;
    mcfg = rv_acpi_table(st, RV_MCFG_SIGNATURE);
    if (mcfg == 0)
        return 0;
    return rv_mcfg_window(mcfg, out);
}

// ACPI 6.5, 5.2.9 (FADT) and 5.2.3.2 (Generic Address Structure): byte offsets
// into the table, read through bytes because the table is untrusted input.
#define RV_FADT_SIGNATURE "FACP"
#define RV_FADT_PM_TMR_BLK 76u
#define RV_FADT_PM_TMR_LEN 91u
#define RV_FADT_FLAGS 112u
#define RV_FADT_X_PM_TMR_BLK 208u
#define RV_FADT_FLAG_TMR_VAL_EXT (1u << 8)
#define RV_FADT_FLAG_HW_REDUCED (1u << 20)
#define RV_GAS_LENGTH 12u
#define RV_GAS_SPACE_MEMORY 0u
#define RV_GAS_SPACE_IO 1u
// IA-PC HPET specification 1.0a, 3.2.4: the table's base address is a GAS at
// offset 40 whose address field is at offset 44.
#define RV_HPET_SIGNATURE "HPET"
#define RV_HPET_BASE_GAS 40u

int rv_acpi_pm_timer(const struct efi_system_table *st, struct rv_acpi_timer *out)
{
    const struct rv_sdt *fadt = rv_acpi_table(st, RV_FADT_SIGNATURE);
    const uint8_t *p = (const uint8_t *)fadt;

    if (out == 0 || fadt == 0 || fadt->length < RV_FADT_FLAGS + 4u)
        return 0;
    uint32_t flags = (uint32_t)rv_load_le(p + RV_FADT_FLAGS, 4);
    // A hardware-reduced platform has no PM timer block (ACPI 6.5, 4.1).
    if ((flags & RV_FADT_FLAG_HW_REDUCED) != 0 || p[RV_FADT_PM_TMR_LEN] != 4)
        return 0;
    out->bits = (flags & RV_FADT_FLAG_TMR_VAL_EXT) != 0 ? 32 : 24;
    if (fadt->length >= RV_FADT_X_PM_TMR_BLK + RV_GAS_LENGTH) {
        const uint8_t *gas = p + RV_FADT_X_PM_TMR_BLK;
        uint64_t address = rv_load_le(gas + 4, 8);
        if (address != 0 && (gas[0] == RV_GAS_SPACE_MEMORY || gas[0] == RV_GAS_SPACE_IO)) {
            out->kind =
                gas[0] == RV_GAS_SPACE_MEMORY ? RV_ACPI_TIMER_PM_MEMORY : RV_ACPI_TIMER_PM_IO;
            out->address = address;
            return 1;
        }
    }
    uint32_t port = (uint32_t)rv_load_le(p + RV_FADT_PM_TMR_BLK, 4);
    if (port == 0 || port > 0xfffcu)
        return 0;
    out->kind = RV_ACPI_TIMER_PM_IO;
    out->address = port;
    return 1;
}

int rv_acpi_hpet(const struct efi_system_table *st, struct rv_acpi_timer *out)
{
    const struct rv_sdt *hpet = rv_acpi_table(st, RV_HPET_SIGNATURE);
    const uint8_t *p = (const uint8_t *)hpet;

    if (out == 0 || hpet == 0 || hpet->length < RV_HPET_BASE_GAS + RV_GAS_LENGTH)
        return 0;
    const uint8_t *gas = p + RV_HPET_BASE_GAS;
    uint64_t address = rv_load_le(gas + 4, 8);
    if (gas[0] != RV_GAS_SPACE_MEMORY || address == 0)
        return 0;
    out->kind = RV_ACPI_TIMER_HPET;
    out->address = address;
    out->bits = 32;
    return 1;
}
