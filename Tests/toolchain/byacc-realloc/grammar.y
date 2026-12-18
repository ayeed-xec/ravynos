/*
 * SPDX-License-Identifier: BSD-2-Clause
 * Copyright (c) 2026 The ravynOS Authors
 *
 * The shape XNU's grammars have: a three-argument realloc over the grammar's own
 * allocator (OSUnserialize.y:134), with the two-argument call written as
 * (realloc)(addr, nsize) so the macro cannot reach it (OSUnserializeXML.y:195).
 * byacc's skeleton grows the parser stack with `realloc(p, n)`; under this
 * prelude that used to be a macro call with the wrong number of arguments.
 * The input nests RV_NEST deep, which forces the skeleton to grow its stack.
 */
%{
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *rv_realloc3(void *addr, size_t osize, size_t nsize);

#define realloc(addr, osize, nsize) rv_realloc3(addr, osize, nsize)

static void *rv_realloc3(void *addr, size_t osize, size_t nsize)
{
	(void)osize;
	return (realloc)(addr, nsize);
}

#ifdef RV_SIZED
/*
 * The second shape (patch 02): an allocator that must be told the size of the
 * block it grows, as XNU's kernel allocator must. The skeleton hands the old
 * size to YYSTACK_REALLOC; this one checks every size it is told against the
 * size it gave out, and never reaches the C library's realloc.
 */
static void *rv_stack_realloc(void *addr, size_t osize, size_t nsize);

#define YYSTACK_REALLOC(addr, osize, nsize) rv_stack_realloc(addr, osize, nsize)
#endif

#define RV_NEST 1200

int yylex(void);
void yyerror(const char *s);
%}

%token NUMBER

%%
input:
	/* empty */
	| input '(' input ')'
	| NUMBER
		{
			/* The grammar's own code keeps the three-argument form. */
			int *cell = realloc(NULL, 0, sizeof(*cell));
			free(cell);
		}
	;
%%

static int rv_open;
static int rv_max;
static int rv_sent;

int yylex(void)
{
	if (rv_sent < RV_NEST) {
		rv_sent++;
		rv_open++;
		if (rv_open > rv_max)
			rv_max = rv_open;
		return '(';
	}
	if (rv_sent < 2 * RV_NEST) {
		rv_sent++;
		rv_open--;
		return ')';
	}
	return 0;
}

#ifdef RV_SIZED
static struct {
	void *addr;
	size_t size;
} rv_stack[2];
static int rv_grown;

static void *rv_stack_realloc(void *addr, size_t osize, size_t nsize)
{
	void *nmem;
	int slot = rv_stack[0].addr == addr ? 0 : 1;

	if (rv_stack[slot].addr != addr || rv_stack[slot].size != osize) {
		fprintf(stderr, "byacc-realloc: the skeleton said %zu bytes for a block of %zu\n",
		    osize, rv_stack[slot].size);
		exit(1);
	}
	nmem = malloc(nsize);
	if (nmem == NULL)
		return NULL;
	if (addr != NULL) {
		memcpy(nmem, addr, osize);
		free(addr);
		rv_grown++;
	}
	rv_stack[slot].addr = nmem;
	rv_stack[slot].size = nsize;
	return nmem;
}
#endif

void yyerror(const char *s)
{
	fprintf(stderr, "yyerror: %s\n", s);
}

int main(void)
{
	if (yyparse() != 0) {
		fprintf(stderr, "byacc-realloc: the grammar did not parse\n");
		return 1;
	}
	if (rv_max < RV_NEST) {
		fprintf(stderr, "byacc-realloc: the stack never nested (%d)\n", rv_max);
		return 1;
	}
#ifdef RV_SIZED
	if (rv_grown < 2) {
		fprintf(stderr, "byacc-realloc: the sized allocator never grew a stack (%d)\n", rv_grown);
		return 1;
	}
	printf("byacc-realloc: sized allocator grew the stacks %d times\n", rv_grown);
#endif
	printf("byacc-realloc: nested %d deep\n", rv_max);
	return 0;
}
