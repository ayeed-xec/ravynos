/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

#include <IOKit/IOLib.h>

#include "RVPL031RTC.h"

#define RTCDR 0x000   /* data: the current count */
#define RTCLR 0x008   /* load */
#define RTCCR 0x00c   /* control: bit 0 starts the counter */
#define RTCIMSC 0x010 /* interrupt mask */
#define RTCICR 0x01c  /* interrupt clear */
#define RTCPERIPHID0 0xfe0

#define super IORTC
OSDefineMetaClassAndStructors(RVPL031RTC, IORTC);

static inline uint32_t rd32(volatile uint8_t *base, uint32_t off)
{
    return *(volatile uint32_t *)(base + off);
}

static inline void wr32(volatile uint8_t *base, uint32_t off, uint32_t value)
{
    *(volatile uint32_t *)(base + off) = value;
}

bool RVPL031RTC::start(IOService *provider)
{
    uint32_t secs;

    if (!super::start(provider))
        return false;
    _map = provider->mapDeviceMemoryWithIndex(0, kIOMapInhibitCache);
    if (!_map) {
        IOLog("RVPL031RTC: cannot map the registers\n");
        return false;
    }
    _regs = (volatile uint8_t *)_map->getVirtualAddress();
    if ((rd32(_regs, RTCPERIPHID0) & 0xff) != 0x31) {
        IOLog("RVPL031RTC: peripheral id 0x%x is not a PL031\n", rd32(_regs, RTCPERIPHID0));
        return false;
    }
    if ((rd32(_regs, RTCCR) & 1) == 0)
        wr32(_regs, RTCCR, 1);
    wr32(_regs, RTCIMSC, 0);
    secs = rd32(_regs, RTCDR);
    IOLog("RVPL031RTC: %u seconds since 1970\n", secs);
    IOService::publishResource("IORTC", this);
    return true;
}

void RVPL031RTC::free(void)
{
    OSSafeReleaseNULL(_map);
    super::free();
}

long RVPL031RTC::getGMTTimeOfDay(void)
{
    return _regs ? (long)rd32(_regs, RTCDR) : 0;
}

void RVPL031RTC::setGMTTimeOfDay(long secs)
{
    if (_regs && secs >= 0 && secs <= 0xffffffffl)
        wr32(_regs, RTCLR, (uint32_t)secs);
}

void RVPL031RTC::setAlarmEnable(IOOptionBits message)
{
    (void)message;
    if (_regs) {
        wr32(_regs, RTCIMSC, 0);
        wr32(_regs, RTCICR, 1);
    }
}
