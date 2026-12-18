<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Kernel command line arguments reference

These arguments can be specified in `com.ravynos.boot.plist` and on the booter
(`efiloader`) command line.

| Flag             | Description                                                |
|------------------|------------------------------------------------------------|
| -x               | "Safe mode" with minimal driver loading. (DEBUG/DEV)       |
| -s               | Single-user startup                                        |
| -disable_x86_64h | Force pre-Haswell CPU support                              |
| -enable_x86_64h  | Require Haswell or later CPU architecture                  |
| -topo            | Enable CPU topology debug logging
|                  |                                                            |
| acpi_pci_dt_dump | Dump generated PCI DT subtree after ACPI MCFG parse (`=1`) |
| debug            | Flags for Kernel Debugger/KDP (see: osfmk/kern/debug.h)    |
| dart             | Flags for IOPlatformExpert (see: iokit/IOKit/IOKitDebug.h) |
| io               | Debug flags for IOKit                                      |
| iotrace          | Debug flags for IOKit                                      |
| pmtimeout        | Debug flags for IOKit (power management timeout)           |
| dk               | Debug flags for DriverKit(?) (IODK)                        |
| vm_compressor    | Configure the compressed VM pager                          |

### Architecture-specific flags: ARM64
```
    alternate_debugger_init
    alternate_debugger_init_pages
    alternate_debugger_pause_for_load_at_boot
```

### Not documented yet
```
    -corpse_threshold_system_limit
    -cpuid
    -disable_aslr
    -disable_atm
    -disable_cseg_write_protection
    -disable_mtx_chk
    -disable_osreason_debug
    -disable_procref_tracking
    -disable_syscallfilter
    -gzalloc_mode
    -gzalloc_no_dfree_check
    -gzalloc_noconsistency
    -gzalloc_uf_mode
    -gzalloc_wp
    -interrupt_latency_assert_enable
    -kernel_text_ps_4K
    -kill_on_no_paging_space
    -l
    -minimalboot
    -multiq-deep-drain
    -multiq-sanity-check
    -no-copyio-zalloc-check
    -no-zp
    -no_corpses
    -no_shared_cr3
    -no_sigsys
    -no_slto_panic
    -no_vnode_drain
    -no_vnode_jetsam
    -nogzalloc_mode
    -nomsr35h
    -nomt_core
    -novfscache
    -panic_on_exception_triage
    -pmap_disable_kheap_nx
    -pmap_disable_kstack_nx
    -pmap_pagetable_corruption_deassert
    -pmap_pcid_disable
    -pmap_smap_disable
    -pmap_smep_disable
    -pmap_trace
    -progress
    -qos-policy-allow
    -rootdmg-ramdisk
    -rwroot_hack
    -show_pointers
    -unsafe_kernel_text
    -use_hwpagesize
    -vm16k
    -vm_compressor_hybrid
    -vm_compressor_wk
    -vnode_cache_defeat
    -x2apic
    -zc
    -zcache_all
    -zl
    -zleakoff
    -zleakon
    -zp
    -zt
    IgnoreFBTBlacklist
    TSC_deadline_timer
    TSC_sync_margin
    _fpu
    _panicd_corename
    _panicd_ip
    _router_ip
    alt-dyld
    aotlinger
    arm64_maxoffset
    arm_maxoffset
    arp0
    assert
    assertions
    atm_diagnostic_config
    avx512
    bg_preempt
    bootprofile_buffer_size
    bootprofile_interval_ms
    bootprofile_proc_name
    bootprofile_stackshot_flags
    bootprofile_type
    bpret
    clump_size
    colors
    corefile_size_mb
    corpse_for_fatal_memkill
    cpu-factor
    cpumon_ustackshots_trigger_pct
    cpus
    cpus_defeatures
    cs_debug
    cs_enforcement_disable
    cs_enforcement_panic
    cs_library_val_enable
    cs_relax_platform_task_ports
    cwad
    cwae
    darkwake
    dataconstro
    dcc
    delay_above_gb
    developer
    dextrelaunch
    diag
    diagnostic_api
    disable_NO_SMT_threads
    disable_exc_resource
    disable_persona_propogate_check
    drain_uart_sync
    dtrace_dof_mode
    dtrace_kernel_symbol_mode
    dyld_flags
    enable_copyout_shim
    enable_skstb
    enable_skstsct
    enforce_quiesce_safety
    exc_resource_threads
    exc_via_corpse_forking
    execfailurecrashes
    fast_jetsam_enabled
    fastipi
    fastipitimeout
    fill
    firehose_chunk_count
    firehose_io_pages
    fpsimd_fault_popc
    fq_codel
    gzalloc_fc_size
    gzalloc_max
    gzalloc_min
    gzalloc_size
    gzalloc_zscale
    gzname
    halt_restart_timeout
    haltmslog
    haltmspanic
    hfile
    himemory_mode
    hwm_user_cores
    idle_wfe_to_deadline
    ifa_debug
    ifnet_debug
    immediate_NMI
    imp_interactive_receiver
    ina6ddr_nhash
    inaddr_nhash
    initmcl
    intcoproc_unrestricted
    intcpumax
    interrupt_accounting
    interrupt_latency_cap_us
    interrupt_masked_debug_timeout
    interrupt_watchdog
    io_telemetry_limit
    io_throttle_period_tier1
    io_throttle_period_tier2
    io_throttle_period_tier3
    io_throttle_window_tier1
    io_throttle_window_tier2
    io_throttle_window_tier3
    iokit_iomd_setownership_enabled
    iosched
    ip6_checkinterface
    ip_checkinterface
    ipc_portbt
    ipc_strict_reply
    jcon
    jetsam_aging_policy
    jetsam_idle_snapshot
    jtag
    kasan
    kasan.checks
    kasan.free_yield_ms
    kasan.leak_fatal_threshold
    kasan.leak_threshold
    kdp_crashdump_pkt_size
    kdp_ip_addr
    kdp_match_name
    keepsyms
    kern.jetsam_critical_threshold
    kern.jetsam_delta
    kernPOST
    kernPOST_config
    kernel_stack_pages
    kevent_debug
    kextlog
    kmapoff
    kmem
    lapic_dont_panic
    launchdsuffix
    lcks
    legacy_footprint_entitlement_mode
    lo_txstart
    log_executable_mem_entry
    longterm
    lt_tbl_size
    malloc_no_cow
    max_cpumon_interval
    max_cpumon_percentage
    max_jetsam_threads
    max_task_pmem
    max_valid_dma_addr
    maxloreserve
    maxmem
    mbuf_debug
    mbuf_pool
    mcache_flags
    memmap
    meter
    mleak_sample_factor
    mmio_uart
    mseg
    msgbuf
    mtxspin
    multiq_drain_band_limit
    multiq_drain_ceiling
    multiq_drain_depth_limit
    nbuf
    ncl
    nested_panic_max
    net_affinity
    net_rtref
    net_rxpoll
    nexpg
    no-dockfifo-uart
    no32exec
    no_interrupt_masked_debug
    noidle
    npvhash
    nvram_paniclog
    panic_halt
    panic_io_port
    panic_on_cs_killed
    panic_on_unsigned_execute
    panic_restart_timeout
    panic_trace
    panicd_port
    pcie_mmio_uart
    pgtrace
    phyreadmaxus
    phys_carveout_mb
    phywritemaxus
    pmap_asserts
    pmap_inp_max
    pmap_ledgers_panic
    pmap_ledgers_panic_leeway
    pmap_stats_assert
    pmap_trace
    pmsafe_debug
    policy_check
    poll
    preempt
    prioritize_launch
    qos_override_mode
    radar_20804515
    rd
    rlog
    rootdev
    rootpath
    rp
    rp0
    rp1
    rt_ini_count
    rte_debug
    sched_clutch_bucket_interactive_pri
    sched_clutch_bucket_interactivity_delta_usecs
    sched_clutch_bucket_pri_boost
    sched_debug
    sched_decay_penalty
    sched_decay_usage_age_factor
    sched_pri_decay_limit
    secluded_for_apps
    secluded_for_fbdp
    secluded_for_filecache
    secluded_for_iokit
    secluded_mem_mb
    secluded_shutoff_mb
    serial
    serialbaud
    serverperfmode
    setpowerstate_panic
    sigrestrict
    slto_us
    socket_debug
    stackshot_maxsz
    statistics
    stop_clocks
    swd_panic
    swd_sleeptimeout
    swd_timeout
    swd_wakereason_panic
    swd_waketimeout
    task_exc_guard_default
    task_iomon_interval_secs
    task_iomon_limit_mb
    task_policy_suppression_flags
    task_wakeups_monitor_interval
    task_wakeups_monitor_rate
    task_wakeups_monitor_ustackshots_trigger_pct
    tbi
    tcp_log
    telemetry_buffer_size
    telemetry_notification_leeway
    telemetry_sample_all_tasks
    telemetry_sample_rate
    tg_adaptive
    timebase_validation
    tlbto_us
    tlto_us
    trace
    trace_panic
    trace_wake
    trace_wrap
    tracephyreadus
    tracephywriteus
    ts_htable_buckets
    turnstile_max_hop
    uncore_pmi_mask
    unique_persona
    unrestrict_coalition_syscalls
    unsafe
    up_style_idle_exit
    urgency_notification_abstime
    use_contiguous_hint
    user_jop
    user_ts_jop
    validation_disables
    vm_check_map_sanity
    vm_compression_limit
    vm_compressor_codec
    vm_compressor_validation
    vm_footprint_suspend_allowed
    vm_map_debug_apple_protect
    vm_map_debug_fourk
    vm_map_executable_immutable
    vm_map_executable_immutable_verbose
    vm_memory_malloc_no_cow_mask
    vm_object_tracking
    vm_page_bg_exclude_external
    vm_page_bg_mode
    vm_page_bg_target
    vm_protect_privileged_from_untrusted
    vm_restricted_to_single_processor
    vm_rtfault_records
    vmcomp_ecluster
    vmcomp_threads
    vmpgo_pcluster
    vmpgoi_maxlaundry
    vnguard
    vps_dynamic_priority_enabled
    vti
    wdt
    wfe_events_sec
    wfi
    workaround_41447923
    wpkernel
    wql_tsize
    wqp_tsize
    wqsize
    wqt_min_free
    yield
    yield_delay_us
    zalloc_debug
    zcc_depot_element_count
    zcc_magazine_element_count
    zelems
    zfactor
    zleak-allocs
    zleak-traces
    zlog
    zone_map_jetsam_limit
    zp-factor
    zp-scale
    zrecs
    zsize
```

## What the loader hands an x86_64 kernel

`Boot/loader` enters an x86_64 Mach-O kernel the way XNU's `osfmk/x86_64/start.s`
expects: 32-bit protected mode, paging off, `eax` holding the physical address of a
`boot_args` structure (`pexpert/pexpert/i386/boot.h`, version 2 revision 1). This
section is the contract for every field, the device tree and the memory around the
kernel. `Tests/boot/smoke-xnu-handoff.sh` boots the Mach-O test kernel
(`Boot/testkernel/kernel.c`), which checks each statement below that a kernel can
observe and refuses the hand-off otherwise; `Tests/boot/handoff-units.sh` covers the
arithmetic on the host.

An ELF test kernel (`Boot/run.sh --entry elf`, the default) gets the same device tree,
frequencies and random seed, but is loaded where the firmware allocates its pages and
gets no `SetVirtualAddressMap`: that path exists for the loader's own smokes.

### Placement

XNU for x86_64 is linked to run at `0xffffff8000200000` with `__HIB` at
`0xffffff8000100000`, and its physical address is the virtual one minus
`0xffffff8000000000`. The loader places every segment at exactly that physical
address and sets `kslide` to zero.

1. The range the kernel needs is `[kaddr, kaddr + ksize)` plus the pages XNU takes
   straight above it for its first page tables before it reads the memory map
   (`Idle_PTs_init` and `physmap_init` in `osfmk/i386/i386_init.c`): 1024 pages and
   2 more per GiB of physical memory.
2. The loader prints the firmware's memory map on serial, one line for each run of
   adjacent descriptors of one type, at most 192 lines:
   `RVLOADER mmap type=<hex> start=<hex> pages=<hex> attr=<hex>`, closed by
   `RVLOADER mmap-end descriptors=<n> runs=<n> printed=<n> descriptor-size=<n>`.
3. Each page of the range is classified from that map. Conventional memory is free.
   Boot-services code and data and loader code and data are reclaimable: the firmware
   gives them up at `ExitBootServices`. Anything else (reserved, ACPI NVS and reclaim,
   runtime code and data, MMIO, unusable, persistent, or a hole) blocks the placement.
4. A blocked placement is refused, before and again after `ExitBootServices`, with
   `RVLOADER ERR placement blocked start=<range> end=<range> at=<page> type=<type>`.
   The loader never moves the kernel and never overwrites a page the firmware keeps.
5. Otherwise the loader builds the kernel and its arena in a staging area elsewhere
   below 4 GiB, allocates the free pages of the destination so the firmware cannot
   hand them out, calls `ExitBootServices`, and only then copies the staging area to
   the destination from the 32-bit hand-off code, with paging off. The serial line is
   `RVLOADER placement reclaim|free start= end= free-pages= reclaim-pages=`.

Under QEMU `q35` with OVMF the range always holds boot-services data (OVMF's own
pool at 9 MiB and above), so the staged copy is the normal case. While the machine
offers ACPI S3, OVMF also keeps `0x800000`-`0x8fffff` as ACPI NVS for good, and a
kernel whose range reaches 8 MiB is refused; the XNU platform therefore runs with
`-global ICH9-LPC.disable_s3=1` (`Boot/run-xnu.sh`, `Boot/run.sh --s3 off`).

A slide is the way to boot on a machine whose firmware keeps memory in the range.
XNU supports one (`kslide`, a multiple of 2 MiB the booter applies to every address),
but only for a kernel the booter has rebased, which needs the image's relocation
information; the loader does not implement it and says so by refusing.

### The arena

Everything the loader builds for the kernel is in one arena, page-aligned, straight
after the kernel's last segment and inside `ksize`, so XNU's static map covers it and
its first free page (`kaddr + ksize`) is the one after it:

| Order | Content | Size |
|---|---|---|
| 1 | `boot_args` | 1 page |
| 2 | device tree | from the tree's content |
| 3 | EFI memory map | the firmware's map plus room for 64 more descriptors |
| 4 | EFI runtime window | one page for each page of an `EFI_MEMORY_RUNTIME` region, plus 64 |

Later stages put a RAM disk, driver images and kernel-collection parts between the
memory map and the runtime window and name each in `/chosen/memory-map`
(`RAMDisk`, `Driver-<address>`, and so on); `rv_arena_layout` in
`Boot/loader/placement.c` is the one place that orders the arena.

### boot_args fields

| Field | Value | Why |
|---|---|---|
| `Revision`, `Version` | 1, 2 | Revision 1 is `kBootArgsRevision1` ("added KC_hdrs_addr", `pexpert/pexpert/i386/boot.h`): `i386_init.c` reads `KC_hdrs_vaddr` only when `Revision` is at least 1, so a later kernel-collection boot is honoured. Version 2 (`kBootArgsVersion`) is the layout XNU 12377 reads |
| `efiMode` | 64 | `kBootArgsEfiMode64`: 64-bit firmware, so XNU uses the 64-bit runtime tables |
| `debugMode`, `flags` | 0 | no boot debugger; none of the `kBootArgsFlag*` bits applies: no reboot-on-panic request, no HiDPI or black-background display hint, no login, install or recovery boot, and no CSR bit (see `csrActiveConfig`) |
| `CommandLine` | the first of: the firmware's LoadOptions for the loader image; the `boot-args` line of `\rvynos.cfg` on the boot volume; the built-in `rvynos w1-harness debug=0x14e` | `rv_set_command_line` in `Boot/loader/main.c` tries them in that order |
| `MemoryMap`, `MemoryMapSize`, `MemoryMapDescriptorSize`, `MemoryMapDescriptorVersion` | the map `ExitBootServices` accepted, in the arena | the loader never calls `GetMemoryMap` after `ExitBootServices`; runtime descriptors carry the `VirtualStart` given to `SetVirtualAddressMap` |
| `VideoV1`, `Video` | the firmware's GOP mode, both layouts | XNU reads `Video` and falls back to `VideoV1` (`pexpert/i386/pe_init.c`); both are zero when there is no GOP or the framebuffer is above 4 GiB |
| `deviceTreeP`, `deviceTreeLength` | physical address and byte length of the flattened tree | length is the tree's, not the pages reserved |
| `kaddr` | physical address of the lowest segment | |
| `ksize` | from `kaddr` to the end of the arena | XNU's `physfree` starts at `kaddr + ksize` |
| `efiRuntimeServicesPageStart`, `PageCount` | the runtime window: first physical page and page count | see "EFI runtime services" |
| `efiRuntimeServicesVirtualPageStart` | the window's first virtual page (`0xffffff8000000000 + physical`, in pages) | |
| `efiSystemTable` | low 32 bits of the system table's virtual address after `SetVirtualAddressMap` | `efi_init` reads the table at `ml_static_ptovirt(efiSystemTable)` |
| `kslide` | 0 | see "Placement" |
| `performanceDataStart`, `performanceDataSize` | 0 | the loader records no boot performance data |
| `keyStoreDataStart`, `keyStoreDataSize` | 0 | no FileVault key store exists before the kernel |
| `bootMemStart`, `bootMemSize` | the arena | the memory the booter allocated beyond the kernel image |
| `PhysicalMemorySize` | sum of the map's RAM descriptors, including ACPI and firmware-reserved RAM types | installed memory, not the top address |
| `FSBFrequency` | the local APIC timer's input clock in Hz, as measured | see "Frequencies" |
| `pciConfigSpaceBaseAddress`, `StartBusNumber`, `EndBusNumber` | the ECAM window of the ACPI MCFG table | zero when the firmware has no MCFG |
| `csrActiveConfig`, `csrCapabilities` | 0 | `bsd/kern/kern_csr.c` reads `csrActiveConfig` only when `flags` has `kBootArgsFlagCSRActiveConfig`; the loader sets neither, so system integrity protection is fully on. The loader has no authenticated place to read a relaxed configuration from, and a constant in the booter would be a back door |
| `boot_SMC_plimit` | 0 | no SMC |
| `bootProgressMeterStart`, `bootProgressMeterEnd` | 0 | the loader draws no progress meter |
| `apfsDataStart`, `apfsDataSize` | 0 | no APFS volume keys are handed over |
| `KC_hdrs_vaddr` | 0 | a plain kernel has no collection header. A file-set collection is entered at its kernel's `LC_UNIXTHREAD` and this field must then hold the collection header's linked address; the collection stage sets it when XNU itself is linked into one |
| `arv*`, `bsARV*` | 0 | no authenticated root volume |

### Device tree

The tree is Apple's flattened format (`pexpert/pexpert/device_tree.h`), built by
`Boot/loader/dtree.c` and sized from its content.

| Node | Property | Value |
|---|---|---|
| `/` | `compatible` | `ravynos,vm`; no `model` is set |
| `/chosen` | `boot-args` | the command line |
| `/chosen` | `random-seed` | 64 bytes; see "Random seed" |
| `/chosen/memory-map` | `DeviceTree` | `{ uint32 physical address, uint32 length }` of the tree, the form `IODTGetLoaderInfo` (`iokit/Kernel/IODeviceTreeSupport.cpp`) reads for every entry of this node |
| `/efi` | `firmware-vendor` | the firmware's vendor string, UTF-16 |
| `/efi` | `firmware-revision` | `uint32` from the system table |
| `/efi` | `firmware-abi` | `EFI64` |
| `/efi/runtime-services` | `table` | `uint64` virtual address of the runtime-services table after `SetVirtualAddressMap` |
| `/efi/configuration-table/<GUID>` | `guid`, `table`, `alias` | one node for each firmware configuration table: the 16-byte GUID, the table's `uint64` physical address, and `alias` (`ACPI_20`, `ACPI`, `SMBIOS`, `SMBIOS3`) for the ones XNU's platform code looks up by name |
| `/efi/platform` | `FSBFrequency`, `TSCFrequency` | `uint64` Hz; see "Frequencies" |
| `/efi/platform` | `InitialTSC` | `uint64` TSC value when the loader started |
| `/efi/platform` | `ARTFrequency` | `uint64` Hz, only when CPUID leaf 15H reports a crystal frequency |
| `/efi/platform` | `system-id` (absent) | not published yet, deliberately: on x86_64 `IOPlatformExpert.cpp` derives `IOPlatformUUID` from this 16-byte value (else `/options` `platform-uuid`, also absent), and the only honest source is the SMBIOS type 1 UUID, which the loader does not parse yet. A constant or random value would give every machine, or every boot, a false identity. Until then `IOPlatformUUID` is unset; its only reader is `gethostuuid(2)` (`bsd/kern/sys_generic.c` through `IOBSDGetPlatformUUID`), a user-space request that then fails rather than lies. Open item for the loader: read SMBIOS type 1 from the `SMBIOS`/`SMBIOS3` table and publish it when it is not all zero or all ones |
| `/cpus/cpu@0` | `device_type`, `reg` | `cpu`, 0 |

`/chosen/memory-map` is where later stages add `RAMDisk`, `Driver-<address>` and the
kernel-collection entries, each `{address, length}`.

### EFI runtime services

`efi_init` (`osfmk/i386/AT386/model_dep.c`) maps each `EFI_MEMORY_RUNTIME` descriptor
at its `VirtualStart` with `pmap_map_bd`, which fills existing page-table entries and
cannot create any. The only kernel address range that has page tables that early is
the static map of `[0, kaddr + ksize)` at `0xffffff8000000000`. So the loader:

1. reserves the runtime window in the arena, one page for each runtime page;
2. gives every runtime descriptor a `VirtualStart` in that window, in map order, and
   leaves `VirtualStart` zero in every other descriptor;
3. computes where the system table and the runtime-services table will be, before the
   call, from the descriptors that hold them;
4. calls `SetVirtualAddressMap(MapSize, DescriptorSize, DescriptorVersion, Map)` once,
   after `ExitBootServices`, with the map `ExitBootServices` accepted.

The serial lines are one `RVLOADER rt type= phys= pages= virt=` for each region and
`RVLOADER svam-ok regions= pages= window= window-pages= system-table=
runtime-services=`. The test kernel maps the window with its own page tables, unmaps
the regions' physical addresses, checks both tables' signatures and CRC-32, and calls
`GetTime`, `GetNextVariableName` and `GetVariable` through the virtual addresses.

### Frequencies

XNU's `tsc_init` (`osfmk/i386/tsc.c`) needs the TSC frequency and the bus clock the
local APIC timer counts. Under TCG neither CPUID leaf 15H nor the platform MSRs give
them, so the loader measures both after `ExitBootServices`, against the ACPI PM
timer (3579545 Hz, found through the FADT) or the HPET when the FADT names no PM
timer, and uses CPUID 15H/16H only when the processor reports a crystal frequency.

- `TSCFrequency`: TSC ticks per second.
- `FSBFrequency` (device tree and `boot_args`): the local APIC timer's input clock in
  Hz, measured with the divide configuration at 1.
- The serial line `RVLOADER tsc source= hz= error-ppm= bus-hz= bus-error-ppm=
  initial=` states the bound of the measurement itself: each reference read is
  bracketed by two TSC reads and may lie anywhere between them, and the reference
  counts in whole ticks, so the bound is half of both brackets over the TSC interval
  plus two ticks over the reference interval. The interval is a twentieth of a
  second; under QEMU TCG the bound comes to 15 ppm for the TSC and 22 ppm for the
  bus clock. The reference oscillator's own tolerance is not in the figure: the
  kernel's clock is as accurate as the firmware's timer, no more.
- The test kernel measures both again against the 8254 timer and refuses a
  difference above 5000 ppm.

Stock `tsc_init` (`osfmk/i386/tsc.c`) never reads `TSCFrequency`. What it does
depends on the CPU family `cpuid.c` assigns, and under QEMU TCG every path but one
fails:

- A hypervisor that reports both frequencies in CPUID leaf 0x40000010 is used
  before any family check. Whether TCG offers that leaf is not verified.
- Skylake, Kaby Lake, Comet Lake, Ice Lake: TSC = ART × N / M from CPUID leaf 15H
  (`ARTFrequency` from `/efi/platform`, else a constant). TCG has no leaf 15H, so N
  and M are 0 and the conversion divides by zero.
- Every other family except Penryn (the `default:` case, Nehalem through Broadwell):
  reads `FSBFrequency` (falling back to `BASE_NHM_CLOCK_SOURCE` when it is 0, so it
  never reaches the `EFI not supported` panic) and takes the bus ratio from
  `MSR_PLATFORM_INFO` bits 15:8. QEMU 8.2.2 TCG reads that MSR as 0 (measured with a
  probe kernel: `platform_info=0x0000000000000000` on Penryn and Skylake-Client), so
  `tscGranularity` is 0 and `tsc.c` divides by it.
- Penryn: reads `FSBFrequency` and the ratio from `IA32_PERF_STS` bits 44:40. TCG
  reports `perf_sts=0x00000400000003e8`, ratio 4, so the kernel computes a TSC of
  4 × the loader's bus value; with the bus clock QEMU's TSC implies, the time base
  runs at the wrong rate (4 GHz assumed against ~2.3 GHz measured).

S06's `x86-cpu-vendor` patch is what makes the kernel prefer the two measured values.

### Random seed

`/chosen/random-seed` is 64 bytes, the XOR of every source that answers: the
firmware's `EFI_RNG_PROTOCOL`, `RDSEED` and `RDRAND`. The serial line
`RVLOADER random-seed sources=<mask>` names them (1, 2, 4). With no source the loader
refuses to boot (`RVLOADER ERR random-seed`): a constant or a clock is never a seed.
OVMF offers the protocol when the machine has a `virtio-rng-pci` device.
