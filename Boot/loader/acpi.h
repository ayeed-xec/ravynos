// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#ifndef RV_LOADER_ACPI_H
#define RV_LOADER_ACPI_H

#include <stdint.h>

#include "efi.h"

// S04: the PCI configuration window boot_args carries (pciConfigSpace*).
struct rv_pci_window {
    uint64_t base;      // ECAM base address
    uint32_t start_bus; // first bus number the window covers
    uint32_t end_bus;   // last bus number the window covers
};

// Read the firmware's ACPI tables through the UEFI configuration table and
// return the memory-mapped PCI configuration window MCFG describes.
// Returns 1 and fills *out when an allocation is found, 0 otherwise.
int rv_acpi_pci_window(const struct efi_system_table *st, struct rv_pci_window *out);

#endif
