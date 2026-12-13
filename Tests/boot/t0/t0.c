/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 The ravynOS Authors */

/*
 * T0: the first Darwin program. It reads the argument vector and environment
 * the kernel placed on the stack, prints both, and exits 42, so a boot can be
 * judged by what reaches the serial line and by the status the kernel records.
 */

extern long t0_write(int fd, const void *buf, unsigned long len);

static void put(int fd, const char *s, unsigned long n)
{
    while (n > 0) {
        const long wrote = t0_write(fd, s, n);
        if (wrote <= 0) {
            return;
        }
        s += wrote;
        n -= (unsigned long)wrote;
    }
}

static unsigned long length(const char *s)
{
    unsigned long n = 0;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static void puts(const char *s)
{
    put(1, s, length(s));
}

static void put_unsigned(unsigned long v)
{
    char digits[24];
    int i = 0;

    do {
        digits[i++] = (char)('0' + (v % 10));
        v /= 10;
    } while (v != 0);
    while (i > 0) {
        put(1, &digits[--i], 1);
    }
}

static void put_entry(const char *name, unsigned long index, const char *value)
{
    puts(name);
    puts("[");
    put_unsigned(index);
    puts("]=");
    puts(value);
    puts("\n");
}

int t0_main(long *stack)
{
    const int argc = (int)stack[0];
    char **argv = (char **)(stack + 1);
    char **envp = argv + argc + 1;
    int i;

    puts("t0: begin\n");
    for (i = 0; i < argc; i++) {
        put_entry("argv", (unsigned long)i, argv[i]);
    }
    for (i = 0; envp[i] != (char *)0; i++) {
        put_entry("env", (unsigned long)i, envp[i]);
    }
    puts("t0: exit 42\n");
    return 42;
}
