/* avp360: o fim da memoria passa por aqui. Todo malloc/calloc/realloc/memalign do titulo (motor, jogo, musica, filmes,
 * operator new) e ligado com --wrap: quando falta memoria, em vez de devolver NULL, devolve ao sistema o que e so cache
 * (blocos de .rez, texturas paradas na GPU) e tenta de novo. Por fim solta uma reserva guardada para essa hora. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <sched.h>
#include <stdint.h>
#include <string.h>
#include "xfcache.h"
#include "../d3d7/xdev.h"

void *__real_malloc(size_t n);
void *__real_calloc(size_t n, size_t size);
void *__real_realloc(void *p, size_t n);
void *__real_memalign(size_t align, size_t n);

enum { SPARE_BYTES = 2 << 20, TRIES = 5 };
static void *volatile g_spare;
static volatile unsigned g_reliefs, g_failures;
static volatile int g_busy;

unsigned avp360_release_sounds(unsigned bytes);	/* soundmgr.cpp: sons parados */

static pthread_t g_game_thread;
static volatile int g_game_known;

void avp360_mem_init(void)
{
	g_game_thread = pthread_self();
	g_game_known = 1;
	if (!g_spare)
		g_spare = __real_malloc(SPARE_BYTES);
}
/* O longjmp de falta de memoria do LithTech so vale na thread do jogo: a pilha guardada e a dela. */
int avp360_on_game_thread(void) { return g_game_known && pthread_equal(pthread_self(), g_game_thread); }
void avp360_mem_stats(unsigned *reliefs, unsigned *failures) { *reliefs = g_reliefs; *failures = g_failures; }

/* Solta alguma coisa; 0 se nao ha mais nada. Uma thread por vez, e nunca de dentro dela mesma. */
static int relieve(size_t n, int attempt)
{
	if (__sync_lock_test_and_set(&g_busy, 1)) {
		sched_yield();	/* outra thread ja esta liberando: so tenta de novo */
		return 1;
	}
	const unsigned count = __sync_add_and_fetch(&g_reliefs, 1);
	const size_t want = n * 2 > (4u << 20) ? n * 2 : 4u << 20;
	size_t freed = xdev_release_memory(want);	/* so faz algo na thread do jogo */
	if (freed < want)
		freed += xfc_trim(attempt > 0);
	if (freed < want && attempt > 0 && avp360_on_game_thread())
		freed += avp360_release_sounds((unsigned)(want - freed));
	if (!freed && attempt > 0 && g_spare) {
		free(g_spare);
		g_spare = NULL;
		freed = SPARE_BYTES;
	}
	if (count <= 16 || (count & 255) == 0)
		fprintf(stderr, "avp2: faltou memoria para %u bytes (vez %u): soltei %u KB de cache\n", (unsigned)n, count,
			(unsigned)(freed >> 10));
	__sync_lock_release(&g_busy);
	/* The first pass deliberately skips idle sounds and only trims half the cache.
	 * Always allow the second pass, even if the first one found nothing. */
	return freed != 0 || attempt == 0;
}

static void failed(size_t n)
{
	if (__sync_add_and_fetch(&g_failures, 1) <= 16)
		fprintf(stderr, "avp2: SEM MEMORIA: %u bytes, nada mais para soltar\n", (unsigned)n);
}

#if defined(AVP2_HEAPPROF)
static void prof_add(void *p, uint32_t *frame);
static void prof_del(void *p);
#define PROF_ADD(p) prof_add(p, (uint32_t *)__builtin_frame_address(0))
#else
#define PROF_ADD(p) ((void)0)
#define prof_del(p) ((void)0)
#endif

#define WITH_RELIEF(call, bytes) \
	void *r = call; \
	for (int i = 0; !r && (bytes) && (bytes) < 0x20000000u && i < TRIES && relieve(bytes, i); i++) \
		r = call; \
	if (!r && (bytes)) \
		failed(bytes); \
	PROF_ADD(r); \
	return r

void *__wrap_malloc(size_t n) { WITH_RELIEF(__real_malloc(n), n); }
void *__wrap_realloc(void *p, size_t n) { prof_del(p); WITH_RELIEF(__real_realloc(p, n), n); }
void *__wrap_memalign(size_t align, size_t n) { WITH_RELIEF(__real_memalign(align, n), n); }
void *__wrap_calloc(size_t n, size_t size)
{
	const size_t bytes = size && n > 0xffffffffu / size ? 0xffffffffu : n * size;
	WITH_RELIEF(__real_calloc(n, size), bytes);
}
#if defined(AVP2_HEAPPROF)
/* Diagnostico (cmake -DAVP2_HEAPPROF=ON): quem pediu o que esta vivo no heap, por pilha de 5 chamadas. So no Xenia: a
 * tabela sozinha come 16 MB. */
enum { PTRS = 1 << 20, SITES = 1 << 15, DEPTH = 5 };
static struct { void *p; uint32_t size, site; } g_ptrs[PTRS];
static struct { uint32_t pc[DEPTH], live, count, peak; } g_sites[SITES];
static uint32_t g_live, g_next_report = 48u << 20, g_lost;
static volatile int g_prof_lock;

void avp360_heap_report(const char *why)
{
	static uint32_t order[40];
	fprintf(stderr, "avp2: heap[%s] vivo %u KB (perdidos %u)\n", why, (unsigned)(g_live >> 10), (unsigned)g_lost);
	for (int n = 0; n < 40; n++) {
		uint32_t best = 0;
		for (uint32_t i = 1; i < SITES; i++) {
			if (g_sites[i].live <= g_sites[best].live)
				continue;
			int seen = 0;
			for (int k = 0; k < n; k++)
				seen |= order[k] == i;
			if (!seen)
				best = i;
		}
		if (!best)
			break;
		order[n] = best;
		fprintf(stderr, "avp2: heap %7u KB x%-6u %08x %08x %08x %08x %08x\n", (unsigned)(g_sites[best].live >> 10),
			(unsigned)g_sites[best].count, (unsigned)g_sites[best].pc[0], (unsigned)g_sites[best].pc[1],
			(unsigned)g_sites[best].pc[2], (unsigned)g_sites[best].pc[3], (unsigned)g_sites[best].pc[4]);
	}
}
static void prof_add(void *p, uint32_t *frame)
{
	if (!p)
		return;
	uint32_t pc[DEPTH] = { 0 }, h = 2166136261u;
	for (int i = 0; i < DEPTH; i++) {
		uint32_t *next = (uint32_t *)frame[0];
		if (next <= frame || ((uint32_t)next & 3))
			break;
		frame = next;
		pc[i] = frame[1];
		h = (h ^ pc[i]) * 16777619u;
	}
	const uint32_t size = malloc_usable_size(p);
	int report = 0;
	while (__sync_lock_test_and_set(&g_prof_lock, 1))
		sched_yield();
	uint32_t s = 1 + h % (SITES - 1);
	for (int i = 0; i < 64; i++, s = 1 + s % (SITES - 1))
		if (!g_sites[s].pc[0] || memcmp(g_sites[s].pc, pc, sizeof pc) == 0)
			break;
	memcpy(g_sites[s].pc, pc, sizeof pc);
	uint32_t k = ((uint32_t)p >> 3) * 2654435761u >> 12;
	int i = 0;
	for (; i < 4096 && g_ptrs[k].p && g_ptrs[k].p != (void *)1; i++)
		k = (k + 1) & (PTRS - 1);
	if (i < 4096) {
		g_ptrs[k].p = p; g_ptrs[k].size = size; g_ptrs[k].site = s;
		g_sites[s].live += size; g_sites[s].count++;
		g_live += size;
		if (g_live > g_next_report) {
			g_next_report = g_live + (40u << 20);
			report = 1;
		}
	}
	else
		g_lost++;
	__sync_lock_release(&g_prof_lock);
	if (report)
		avp360_heap_report("subindo");
}
static void prof_del(void *p)
{
	if (!p)
		return;
	while (__sync_lock_test_and_set(&g_prof_lock, 1))
		sched_yield();
	uint32_t k = ((uint32_t)p >> 3) * 2654435761u >> 12;
	for (int i = 0; i < 4096 && g_ptrs[k].p; i++, k = (k + 1) & (PTRS - 1))
		if (g_ptrs[k].p == p) {
			g_sites[g_ptrs[k].site].live -= g_ptrs[k].size;
			g_sites[g_ptrs[k].site].count--;
			g_live -= g_ptrs[k].size;
			g_ptrs[k].p = (void *)1;
			break;
		}
	__sync_lock_release(&g_prof_lock);
}
void __real_free(void *p);
void __wrap_free(void *p) { prof_del(p); __real_free(p); }
#endif
