/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#ifndef RVVIRT_PMGR_H
#define RVVIRT_PMGR_H

#include <IOKit/IOPMGR.h>

#include "rvvirt.h"

/*
 * CPU power for the RVVIRT board over PSCI (design-arm64-board.md 2.9 step 6):
 * cpu_boot_thread waits for an IOPMGR before it registers the CPUs. One
 * always-on cluster; no idle state deeper than WFI.
 */
class RVVirtPMGR : public IOPMGR {
    OSDeclareDefaultStructors(RVVirtPMGR);

    enum rvvirt_conduit _conduit;

  public:
    virtual bool start(IOService *provider) override;
    virtual void enableCPUCore(unsigned int cpu_id, uint64_t entry_pa) override;
    virtual void disableCPUCore(unsigned int cpu_id) override;
    virtual void enableCPUCluster(unsigned int cluster_id) override;
    virtual void disableCPUCluster(unsigned int cluster_id) override;
    virtual void initCPUIdle(ml_processor_info_t *info) override;
    virtual void enterCPUIdle(UInt64 *newIdleTimeoutTicks) override;
    virtual void exitCPUIdle(UInt64 *newIdleTimeoutTicks) override;
    virtual void updateCPUIdle(UInt64 *newIdleTimeoutTicks) override;
};

#endif /* RVVIRT_PMGR_H */
