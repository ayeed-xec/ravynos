// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// RavynImage4.kext: started with the platform expert in the boot kernel
// collection, before xnu initialises its trust cache runtime
// (osfmk/kern/startup.c). Its start registers the Image4 and AMFI interfaces
// xnu requires to be in place before late-const is applied, and the MAC
// policy that checks code signatures against the trust caches (ADR-161).

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <mach/kmod.h>

extern "C" int rv_image4_register(void);

static bool rv_image4_registered = false;

static void RavynImage4Register(void)
{
    if (rv_image4_registered)
        return;
    // A policy that did not register would leave signed code unchecked
    // against the trust caches; stop rather than boot that way.
    if (rv_image4_register() != 0)
        panic("RavynImage4: the trust cache code signature policy did not register");
    rv_image4_registered = true;
    IOLog("RavynImage4: Image4 and AMFI trust cache interfaces registered\n");
}

class RavynImage4 : public IOService {
    OSDeclareDefaultStructors(RavynImage4);

  public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
};

#define super IOService
OSDefineMetaClassAndStructors(RavynImage4, IOService);

bool RavynImage4::start(IOService *provider)
{
    if (!super::start(provider))
        return false;
    RavynImage4Register();
    return true;
}

void RavynImage4::stop(IOService *provider)
{
    super::stop(provider);
}

extern "C" kern_return_t RavynImage4_start(struct kmod_info *, void *);
extern "C" kern_return_t RavynImage4_stop(struct kmod_info *, void *);

extern "C" kern_return_t RavynImage4_start(struct kmod_info *, void *)
{
    RavynImage4Register();
    return KERN_SUCCESS;
}

extern "C" kern_return_t RavynImage4_stop(struct kmod_info *, void *)
{
    return KERN_SUCCESS;
}
