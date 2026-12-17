// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
#include "tsc.h"

#define RV_PPM 1000000ull

static uint64_t rv_div_up(uint64_t numerator, uint64_t denominator)
{
    return numerator / denominator + (numerator % denominator != 0);
}

static uint32_t rv_clamp_ppm(uint64_t ppm)
{
    return ppm > UINT32_MAX ? UINT32_MAX : (uint32_t)ppm;
}

// a * b / c without a 128-bit divide the freestanding loader cannot link:
// fails instead when the product leaves 64 bits.
static int rv_mul_div(uint64_t a, uint64_t b, uint64_t c, uint64_t *out)
{
    if (c == 0 || (b != 0 && a > UINT64_MAX / b))
        return -1;
    *out = a * b / c;
    return 0;
}

int rv_tsc_compute(const struct rv_tsc_sample *start, const struct rv_tsc_sample *end,
                   uint64_t reference_hz, uint64_t reference_mask, uint64_t tsc_hz_known,
                   int has_lapic, struct rv_tsc_result *out)
{
    if (start->tsc_b < start->tsc_a || start->tsc_c < start->tsc_b || end->tsc_b < end->tsc_a ||
        end->tsc_c < end->tsc_b)
        return -1;

    out->tsc_error_ppm = 0;
    out->reference_ticks = 0;
    out->bus_hz = 0;
    out->bus_error_ppm = 0;
    if (reference_hz != 0) {
        // The reference was read somewhere inside [tsc_a, tsc_b]; the middle
        // is off by at most half the bracket, at each end of the window.
        uint64_t start_mid = start->tsc_a + (start->tsc_b - start->tsc_a) / 2;
        uint64_t end_mid = end->tsc_a + (end->tsc_b - end->tsc_a) / 2;
        uint64_t ticks = (end->reference - start->reference) & reference_mask;
        if (end_mid <= start_mid || ticks == 0)
            return -1;
        uint64_t tsc_delta = end_mid - start_mid;
        if (rv_mul_div(tsc_delta, reference_hz, ticks, &out->tsc_hz) != 0 || out->tsc_hz == 0)
            return -1;
        uint64_t slack =
            rv_div_up(start->tsc_b - start->tsc_a, 2) + rv_div_up(end->tsc_b - end->tsc_a, 2);
        if (slack > UINT64_MAX / RV_PPM)
            return -1;
        // One reference count of quantisation at each end.
        out->tsc_error_ppm =
            rv_clamp_ppm(rv_div_up(slack * RV_PPM, tsc_delta) + rv_div_up(2 * RV_PPM, ticks));
        out->reference_ticks = ticks;
    }
    else {
        if (tsc_hz_known == 0)
            return -1;
        out->tsc_hz = tsc_hz_known;
    }

    if (has_lapic) {
        // The APIC count was read inside [tsc_b, tsc_c], and it counts down.
        uint64_t start_mid = start->tsc_b + (start->tsc_c - start->tsc_b) / 2;
        uint64_t end_mid = end->tsc_b + (end->tsc_c - end->tsc_b) / 2;
        if (end_mid <= start_mid || start->lapic <= end->lapic)
            return -1;
        uint64_t tsc_delta = end_mid - start_mid;
        uint64_t counts = (uint64_t)start->lapic - end->lapic;
        if (rv_mul_div(counts, out->tsc_hz, tsc_delta, &out->bus_hz) != 0 || out->bus_hz == 0)
            return -1;
        uint64_t slack =
            rv_div_up(start->tsc_c - start->tsc_b, 2) + rv_div_up(end->tsc_c - end->tsc_b, 2);
        if (slack > UINT64_MAX / RV_PPM)
            return -1;
        out->bus_error_ppm =
            rv_clamp_ppm((uint64_t)out->tsc_error_ppm + rv_div_up(slack * RV_PPM, tsc_delta) +
                         rv_div_up(2 * RV_PPM, counts));
    }
    return 0;
}

#if defined(__x86_64__)
// ACPI 6.5, 4.8.3.3: the PM timer runs at 3.579545 MHz.
#define RV_PM_TIMER_HZ 3579545ull
// IA-PC HPET 1.0a, 2.3.4 to 2.3.9: registers and the longest period allowed.
#define RV_HPET_CAPABILITIES 0x000u
#define RV_HPET_CONFIGURATION 0x010u
#define RV_HPET_MAIN_COUNTER 0x0f0u
#define RV_HPET_ENABLE_CNF 1u
#define RV_HPET_MAX_PERIOD_FS 0x05f5e100u
#define RV_FEMTOSECONDS_PER_SECOND 1000000000000000ull
// Intel SDM vol. 3, 11.4 and 11.12: the APIC base MSR, the xAPIC register
// page, and the same registers as MSRs in x2APIC mode.
#define RV_MSR_APIC_BASE 0x1bu
#define RV_APIC_BASE_X2APIC (1u << 10)
#define RV_APIC_BASE_ENABLE (1u << 11)
#define RV_MSR_X2APIC 0x800u
#define RV_LAPIC_LVT_TIMER 0x320u
#define RV_LAPIC_INITIAL_COUNT 0x380u
#define RV_LAPIC_CURRENT_COUNT 0x390u
#define RV_LAPIC_DIVIDE 0x3e0u
#define RV_LAPIC_LVT_MASKED 0x00010000u
#define RV_LAPIC_DIVIDE_BY_1 0xbu
// The window: a twentieth of a second, the best of a few brackets at each end.
#define RV_WINDOW_DIVISOR 20u
#define RV_BRACKET_TRIES 8
#define RV_POLL_LIMIT (1u << 28)

static void rv_cpuid(uint32_t leaf, uint32_t subleaf, uint32_t regs[4])
{
    __asm__ volatile("cpuid"
                     : "=a"(regs[0]), "=b"(regs[1]), "=c"(regs[2]), "=d"(regs[3])
                     : "a"(leaf), "c"(subleaf));
}

static uint64_t rv_rdmsr(uint32_t msr)
{
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

static void rv_wrmsr(uint32_t msr, uint64_t value)
{
    __asm__ volatile("wrmsr" : : "c"(msr), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)));
}

static uint32_t rv_inl(uint16_t port)
{
    uint32_t value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port) : "memory");
    return value;
}

static uint32_t rv_mmio_read32(uint64_t address)
{
    return *(volatile uint32_t *)(uintptr_t)address;
}

static void rv_mmio_write32(uint64_t address, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)address = value;
}

struct rv_lapic {
    int x2apic;
    uint64_t base;
};

static uint32_t rv_lapic_read(const struct rv_lapic *lapic, uint32_t reg)
{
    if (lapic->x2apic)
        return (uint32_t)rv_rdmsr(RV_MSR_X2APIC + (reg >> 4));
    return rv_mmio_read32(lapic->base + reg);
}

static void rv_lapic_write(const struct rv_lapic *lapic, uint32_t reg, uint32_t value)
{
    if (lapic->x2apic)
        rv_wrmsr(RV_MSR_X2APIC + (reg >> 4), value);
    else
        rv_mmio_write32(lapic->base + reg, value);
}

static int rv_lapic_find(struct rv_lapic *lapic)
{
    uint32_t regs[4];
    rv_cpuid(1, 0, regs);
    if (((regs[3] >> 9) & 1) == 0)
        return 0;
    uint64_t base = rv_rdmsr(RV_MSR_APIC_BASE);
    if ((base & RV_APIC_BASE_ENABLE) == 0)
        return 0;
    lapic->x2apic = (base & RV_APIC_BASE_X2APIC) != 0;
    lapic->base = base & 0x000ffffffffff000ull;
    return 1;
}

void rv_tsc_plan(const struct efi_system_table *st, struct rv_tsc_plan *plan)
{
    uint32_t regs[4];
    struct rv_lapic lapic;

    plan->source = RV_TSC_SOURCE_NONE;
    plan->timer.kind = RV_ACPI_TIMER_NONE;
    plan->reference_hz = 0;
    plan->cpuid_hz = 0;
    plan->art_hz = 0;
    plan->has_lapic = rv_lapic_find(&lapic);

    rv_cpuid(0, 0, regs);
    uint32_t max_leaf = regs[0];
    uint64_t cpuid15_hz = 0;
    uint64_t cpuid16_hz = 0;
    if (max_leaf >= 0x15) {
        // Intel SDM vol. 2, CPUID leaf 15H: TSC = ECX * EBX / EAX when all
        // three are enumerated.
        rv_cpuid(0x15, 0, regs);
        if (regs[0] != 0 && regs[1] != 0 && regs[2] != 0) {
            plan->art_hz = regs[2];
            cpuid15_hz = (uint64_t)regs[2] * regs[1] / regs[0];
        }
    }
    if (max_leaf >= 0x16) {
        // Leaf 16H: EAX[15:0] is the processor base frequency in MHz.
        rv_cpuid(0x16, 0, regs);
        cpuid16_hz = (uint64_t)(regs[0] & 0xffffu) * 1000000ull;
    }

    if (rv_acpi_pm_timer(st, &plan->timer)) {
        plan->source = RV_TSC_SOURCE_PM_TIMER;
        plan->reference_hz = RV_PM_TIMER_HZ;
    }
    else if (rv_acpi_hpet(st, &plan->timer)) {
        uint32_t period = rv_mmio_read32(plan->timer.address + RV_HPET_CAPABILITIES + 4);
        if (period != 0 && period <= RV_HPET_MAX_PERIOD_FS) {
            plan->source = RV_TSC_SOURCE_HPET;
            plan->reference_hz = RV_FEMTOSECONDS_PER_SECOND / period;
        }
    }
    if (plan->source == RV_TSC_SOURCE_NONE && cpuid15_hz != 0) {
        plan->source = RV_TSC_SOURCE_CPUID_15;
        plan->cpuid_hz = cpuid15_hz;
    }
    if (plan->source == RV_TSC_SOURCE_NONE && cpuid16_hz != 0) {
        plan->source = RV_TSC_SOURCE_CPUID_16;
        plan->cpuid_hz = cpuid16_hz;
    }
}

static uint64_t rv_reference_read(const struct rv_tsc_plan *plan)
{
    switch (plan->timer.kind) {
    case RV_ACPI_TIMER_PM_IO:
        return rv_inl((uint16_t)plan->timer.address);
    case RV_ACPI_TIMER_PM_MEMORY:
        return rv_mmio_read32(plan->timer.address);
    case RV_ACPI_TIMER_HPET:
        return rv_mmio_read32(plan->timer.address + RV_HPET_MAIN_COUNTER);
    default:
        return 0;
    }
}

// The tightest of a few brackets: a read that an interrupt-like delay (SMM, a
// descheduled virtual CPU) stretched is wider than its neighbours and loses.
static void rv_sample(const struct rv_tsc_plan *plan, const struct rv_lapic *lapic,
                      struct rv_tsc_sample *best)
{
    uint64_t best_width = UINT64_MAX;
    for (int i = 0; i < RV_BRACKET_TRIES; i++) {
        struct rv_tsc_sample s;
        s.tsc_a = rv_rdtsc();
        s.reference = rv_reference_read(plan);
        s.tsc_b = rv_rdtsc();
        s.lapic = plan->has_lapic ? rv_lapic_read(lapic, RV_LAPIC_CURRENT_COUNT) : 0;
        s.tsc_c = rv_rdtsc();
        uint64_t width = s.tsc_c - s.tsc_a;
        if (width < best_width) {
            best_width = width;
            *best = s;
        }
    }
}

int rv_tsc_calibrate(const struct rv_tsc_plan *plan, struct rv_tsc_result *out)
{
    struct rv_lapic lapic = {0, 0};
    uint64_t mask = plan->timer.bits == 24 ? 0xffffffull : 0xffffffffull;
    int measured = plan->source == RV_TSC_SOURCE_PM_TIMER || plan->source == RV_TSC_SOURCE_HPET;

    out->source = plan->source;
    out->tsc_hz = 0;
    out->tsc_error_ppm = 0;
    out->bus_hz = 0;
    out->bus_error_ppm = 0;
    out->reference_ticks = 0;
    if (plan->source == RV_TSC_SOURCE_NONE)
        return -1;
    if (plan->has_lapic && !rv_lapic_find(&lapic))
        return -1;

    uint32_t hpet_config = 0;
    if (plan->source == RV_TSC_SOURCE_HPET) {
        hpet_config = rv_mmio_read32(plan->timer.address + RV_HPET_CONFIGURATION);
        if ((hpet_config & RV_HPET_ENABLE_CNF) == 0)
            rv_mmio_write32(plan->timer.address + RV_HPET_CONFIGURATION,
                            hpet_config | RV_HPET_ENABLE_CNF);
    }
    uint32_t lvt = 0, divide = 0;
    if (plan->has_lapic) {
        // A masked one-shot from the top of the counter: at divide-by-1 it
        // counts the bus clock and cannot interrupt.
        lvt = rv_lapic_read(&lapic, RV_LAPIC_LVT_TIMER);
        divide = rv_lapic_read(&lapic, RV_LAPIC_DIVIDE);
        rv_lapic_write(&lapic, RV_LAPIC_LVT_TIMER, RV_LAPIC_LVT_MASKED);
        rv_lapic_write(&lapic, RV_LAPIC_DIVIDE, RV_LAPIC_DIVIDE_BY_1);
        rv_lapic_write(&lapic, RV_LAPIC_INITIAL_COUNT, 0xffffffffu);
    }

    struct rv_tsc_sample start, end;
    int stuck = 0;
    rv_sample(plan, &lapic, &start);
    if (measured) {
        uint64_t target = plan->reference_hz / RV_WINDOW_DIVISOR;
        uint32_t polls = 0;
        while (((rv_reference_read(plan) - start.reference) & mask) < target) {
            if (++polls == RV_POLL_LIMIT) {
                stuck = 1;
                break;
            }
        }
    }
    else {
        uint64_t target = plan->cpuid_hz / RV_WINDOW_DIVISOR;
        while (rv_rdtsc() - start.tsc_c < target)
            ;
    }
    rv_sample(plan, &lapic, &end);

    if (plan->has_lapic) {
        // Leave the timer stopped and masked, with the divider the firmware
        // had: the kernel programs its own.
        rv_lapic_write(&lapic, RV_LAPIC_INITIAL_COUNT, 0);
        rv_lapic_write(&lapic, RV_LAPIC_DIVIDE, divide);
        rv_lapic_write(&lapic, RV_LAPIC_LVT_TIMER, lvt | RV_LAPIC_LVT_MASKED);
    }
    if (plan->source == RV_TSC_SOURCE_HPET && (hpet_config & RV_HPET_ENABLE_CNF) == 0)
        rv_mmio_write32(plan->timer.address + RV_HPET_CONFIGURATION, hpet_config);
    if (stuck)
        return -1;

    if (rv_tsc_compute(&start, &end, measured ? plan->reference_hz : 0, mask, plan->cpuid_hz,
                       plan->has_lapic, out) != 0)
        return -1;
    if (plan->source == RV_TSC_SOURCE_CPUID_16) {
        // The leaf rounds to a megahertz.
        out->tsc_error_ppm = rv_clamp_ppm(rv_div_up(500000ull * RV_PPM, out->tsc_hz));
        out->bus_error_ppm = rv_clamp_ppm((uint64_t)out->bus_error_ppm + out->tsc_error_ppm);
    }
    return 0;
}
#endif
