/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/attr.h>
#include <sys/snapshot.h>

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: snap mountpoint name\n");
        return 2;
    }
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
        perror("open");
        return 1;
    }
    if (fs_snapshot_create(fd, argv[2], 0) != 0) {
        printf("fs_snapshot_create: errno=%d %s\n", errno, strerror(errno));
        return 1;
    }
    printf("fs_snapshot_create ok\n");
    return 0;
}