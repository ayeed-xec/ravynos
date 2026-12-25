// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026 The ravynOS Authors
//
// The code signature check against the trust caches (ADR-161). xnu asks every
// MAC policy about a Mach-O's code signature when it adds the signature blob
// to the vnode (bsd/kern/ubc_subr.c, ubc_cs_blob_add ->
// mac_vnode_check_signature), which exec does for the main binary
// (bsd/kern/mach_loader.c, load_code_signature). This policy looks the blob's
// cdhash up in the trust caches RavynImage4 holds: a cdhash in a static cache
// is a platform binary, one in a loaded cache is accepted as it is, and one in
// no cache is refused. xnu does not fail an exec on that refusal alone (no
// process-wide enforcement on x86_64), so a second hook, run once the image is
// loaded, refuses an exec whose image has no accepted signature or whose
// cdhash is in no trust cache; that covers unsigned images too.

#include <libkern/libkern.h>

/* mac_policy.h names these types without including their headers. */
#include <mach/mach_types.h>
#include <sys/codesign.h>
#include <sys/errno.h>
#include <sys/event.h>
#include <sys/fcntl.h>
#include <sys/param.h>
#include <sys/proc.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/vnode.h>

// After the headers above (a separate block, so include sorting keeps it last).
#include <security/mac_policy.h>

#include "RavynImage4Internal.h"

static int rv_check_signature(struct vnode *vp, struct label *label, cpu_type_t cpu_type,
                              struct cs_blob *cs_blob, unsigned int *cs_flags,
                              unsigned int *signer_type, int flags, unsigned int platform,
                              char **fatal_failure_desc, size_t *fatal_failure_desc_len)
{
    const uint8_t *cdhash;
    char hex[2 * RVTC_HASH_SIZE + 1];
    TCType_t type;

    (void)vp;
    (void)label;
    (void)cpu_type;
    (void)signer_type;
    (void)flags;
    (void)platform;
    (void)fatal_failure_desc;
    (void)fatal_failure_desc_len;

    cdhash = cs_blob != NULL ? csblob_get_cdhash(cs_blob) : NULL;
    if (cdhash == NULL || cs_flags == NULL) {
        printf("RavynImage4: a code signature without a cdhash: refused\n");
        return EPERM;
    }
    rv_image4_hex(hex, cdhash, RVTC_HASH_SIZE);
    type = rv_image4_lookup(cdhash);
    if (type == kTCTypeStatic || type == kTCTypeEngineering || type == kTCTypeLegacy) {
        *cs_flags |= CS_PLATFORM_BINARY;
        printf("RavynImage4: cdhash %s is in the static trust cache: platform binary\n", hex);
        return 0;
    }
    if (type != kTCTypeInvalid) {
        printf("RavynImage4: cdhash %s is in a loaded trust cache\n", hex);
        return 0;
    }
    printf("RavynImage4: cdhash %s is in no trust cache: refused\n", hex);
    return EPERM;
}

/*
 * The exec-time check. Without process-wide code signing enforcement (off on
 * x86_64 by default, bsd/kern/kern_cs.c) load_machfile ignores a refused or
 * missing signature (bsd/kern/mach_loader.c, "load code signature error"),
 * so the refusal above alone does not stop the exec. Asking for a label
 * update makes xnu call rv_check_exec after the image is loaded
 * (bsd/kern/kern_exec.c, exec_handle_sugid); an error there fails the exec
 * (imgp->ip_mac_return). It refuses an image with no accepted signature,
 * unsigned or refused above, and one whose cdhash is in no trust cache.
 */
static int rv_wants_exec_check(kauth_cred_t old, struct vnode *vp, off_t offset,
                               struct vnode *scriptvp, struct label *vnodelabel,
                               struct label *scriptvnodelabel, struct label *execlabel,
                               struct proc *p, void *macpolicyattr, size_t macpolicyattrlen)
{
    (void)old;
    (void)vp;
    (void)offset;
    (void)scriptvp;
    (void)vnodelabel;
    (void)scriptvnodelabel;
    (void)execlabel;
    (void)p;
    (void)macpolicyattr;
    (void)macpolicyattrlen;
    return 1;
}

static int rv_check_exec(kauth_cred_t old_cred, kauth_cred_t new_cred, struct proc *p,
                         struct vnode *vp, off_t offset, struct vnode *scriptvp,
                         struct label *vnodelabel, struct label *scriptvnodelabel,
                         struct label *execlabel, u_int *csflags, void *macpolicyattr,
                         size_t macpolicyattrlen, int *disjointp)
{
    struct cs_blob *blob;
    const uint8_t *cdhash;
    const char *name;
    int error = 0;

    (void)old_cred;
    (void)new_cred;
    (void)p;
    (void)scriptvp;
    (void)vnodelabel;
    (void)scriptvnodelabel;
    (void)execlabel;
    (void)csflags;
    (void)macpolicyattr;
    (void)macpolicyattrlen;
    (void)disjointp;

    blob = vp != NULL ? csvnode_get_blob(vp, offset) : NULL;
    cdhash = blob != NULL ? csblob_get_cdhash(blob) : NULL;
    if (cdhash == NULL || rv_image4_lookup(cdhash) == kTCTypeInvalid) {
        name = vp != NULL ? vnode_getname(vp) : NULL;
        printf("RavynImage4: exec of %s refused: %s\n", name != NULL ? name : "(unnamed)",
               cdhash == NULL ? "no accepted code signature" : "cdhash in no trust cache");
        if (name != NULL) {
            vnode_putname(name);
        }
        error = EPERM;
    }
    return error;
}

static const struct mac_policy_ops rv_policy_ops = {
    .mpo_cred_check_label_update_execve = rv_wants_exec_check,
    .mpo_cred_label_update_execve = rv_check_exec,
    .mpo_vnode_check_signature = rv_check_signature,
};

static struct mac_policy_conf rv_policy_conf = {
    .mpc_name = "RavynImage4",
    .mpc_fullname = "ravynOS trust cache code signature policy",
    .mpc_labelnames = NULL,
    .mpc_labelname_count = 0,
    .mpc_ops = &rv_policy_ops,
    /* Registered before mac_policy_initmach, and never unloaded. */
    .mpc_loadtime_flags = 0,
    .mpc_field_off = NULL,
    .mpc_runtime_flags = 0,
};

static mac_policy_handle_t rv_policy_handle;

int rv_image4_policy_register(void)
{
    int error = mac_policy_register(&rv_policy_conf, &rv_policy_handle, NULL);

    if (error != 0) {
        printf("RavynImage4: the code signature policy did not register: %d\n", error);
    }
    return error;
}
