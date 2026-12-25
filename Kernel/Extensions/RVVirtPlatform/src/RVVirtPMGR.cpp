/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#include <IOKit/IOLib.h>

#include "RVVirtPMGR.h"

#define super IOPMGR
OSDefineMetaClassAndStructors(RVVirtPMGR, IOPMGR);

bool RVVirtPMGR::start(IOService *provider)
{
    if (!super::start(provider))
        return false;
    _conduit = rvvirt_conduit_from(provider);
    if (_conduit == RVVIRT_CONDUIT_NONE) {
        IOLog("RVVirtPMGR: /arm-io/psci names no hvc or smc method\n");
        return false;
    }
    IOLog("RVVirtPMGR: PSCI over %s\n", _conduit == RVVIRT_CONDUIT_HVC ? "hvc" : "smc");
    registerService();
    return true;
}

void RVVirtPMGR::enableCPUCore(unsigned int cpu_id, uint64_t entry_pa)
{
    uint64_t mpidr;
    int64_t ret;

    if (!rvvirt_cpu_phys_id(cpu_id, &mpidr)) {
        IOLog("RVVirtPMGR: no CPU node for logical CPU %u\n", cpu_id);
        return;
    }
    ret = rvvirt_psci(_conduit, PSCI_CPU_ON_64, mpidr, entry_pa, 0);
    if (ret != 0)
        IOLog("RVVirtPMGR: PSCI CPU_ON 0x%llx at 0x%llx returned %lld\n",
              (unsigned long long)mpidr, (unsigned long long)entry_pa, (long long)ret);
}

void RVVirtPMGR::disableCPUCore(unsigned int cpu_id)
{
    // Runs on the CPU going down, before it parks in WFI (PE_cpu_down); the
    // core stays powered, as disableCPUCore's contract allows.
    (void)cpu_id;
}

void RVVirtPMGR::enableCPUCluster(unsigned int cluster_id)
{
    (void)cluster_id;
}

void RVVirtPMGR::disableCPUCluster(unsigned int cluster_id)
{
    (void)cluster_id;
}

void RVVirtPMGR::initCPUIdle(ml_processor_info_t *info)
{
    IOLog("RVVirtPMGR: CPU phys 0x%x registering\n", (unsigned)info->phys_id);
}

void RVVirtPMGR::enterCPUIdle(UInt64 *newIdleTimeoutTicks)
{
    (void)newIdleTimeoutTicks;
}

void RVVirtPMGR::exitCPUIdle(UInt64 *newIdleTimeoutTicks)
{
    (void)newIdleTimeoutTicks;
}

void RVVirtPMGR::updateCPUIdle(UInt64 *newIdleTimeoutTicks)
{
    (void)newIdleTimeoutTicks;
}
