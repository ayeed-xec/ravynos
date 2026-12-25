/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#ifndef RVVIRT_PLATFORM_EXPERT_H
#define RVVIRT_PLATFORM_EXPERT_H

#include <IOKit/IOPlatformExpert.h>
#include <kern/clock.h>

#include "rvvirt.h"

/*
 * The platform expert of the RVVIRT board (QEMU virt, design-arm64-board.md
 * 4.6): matches the device tree root "ravynos,rvvirt", publishes the CPU nubs
 * and the /arm-io devices, forwards the time of day to the IORTC and halts or
 * restarts through PSCI.
 */
class RVVirtPlatformExpert : public IODTPlatformExpert {
    OSDeclareDefaultStructors(RVVirtPlatformExpert);

    enum rvvirt_conduit _psci;

  public:
    virtual bool start(IOService *provider) override;
    virtual bool configure(IOService *provider) override;
    virtual const char *deleteList(void) override;
    virtual const char *excludeList(void) override;
    virtual void getUTCTimeOfDay(clock_sec_t *secs, clock_nsec_t *nsecs) override;
    virtual void setUTCTimeOfDay(clock_sec_t secs, clock_nsec_t nsecs) override;
    virtual int haltRestart(unsigned int type) override;
};

#endif /* RVVIRT_PLATFORM_EXPERT_H */
