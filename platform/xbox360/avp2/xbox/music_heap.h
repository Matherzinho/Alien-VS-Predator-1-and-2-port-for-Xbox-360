#ifndef AVP360_MUSIC_HEAP_H
#define AVP360_MUSIC_HEAP_H
#include <stdint.h>
#include <stdlib.h>

/* DirectMusic and its resolver share this budget, so a bank load cannot consume the rest of the game's heap. */
typedef struct { uint32_t live, peak, failed, limit; } XMusicHeap;
typedef union { size_t bytes; double align; void *pointer; } XMusicHeader;

/* Keep space for level geometry, textures and sound effects. Unknown statistics
 * still get a bounded budget. An explicit test cap may only lower the result. */
static inline uint32_t xmusic_budget(uint32_t available, uint32_t cap)
{
	const uint32_t reserve = 64u << 20;
	if (available <= reserve) return 0;
	uint32_t room = available - reserve;
	if (room > (24u << 20)) room = 24u << 20;
	return room < cap ? room : cap;
}

static void *xmusic_alloc(void *context, size_t size)
{
	XMusicHeap *heap = (XMusicHeap *)context;
	if (size > heap->limit || sizeof(XMusicHeader) > heap->limit - size)
	{
		__atomic_store_n(&heap->failed, 1, __ATOMIC_RELAXED);
		return NULL;
	}
	const uint32_t bytes = (uint32_t)(size + sizeof(XMusicHeader));
	uint32_t live = __atomic_load_n(&heap->live, __ATOMIC_RELAXED);
	for (;;)
	{
		if (live > heap->limit - bytes)
		{
			__atomic_store_n(&heap->failed, 1, __ATOMIC_RELAXED);
			return NULL;
		}
		if (__atomic_compare_exchange_n(&heap->live, &live, live + bytes, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
			break;
	}
	XMusicHeader *header = (XMusicHeader *)malloc(bytes);
	if (!header)
	{
		__atomic_fetch_sub(&heap->live, bytes, __ATOMIC_RELAXED);
		__atomic_store_n(&heap->failed, 1, __ATOMIC_RELAXED);
		return NULL;
	}
	header->bytes = bytes;
	uint32_t peak = __atomic_load_n(&heap->peak, __ATOMIC_RELAXED);
	while (peak < live + bytes && !__atomic_compare_exchange_n(&heap->peak, &peak, live + bytes, 0,
		__ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
	return header + 1;
}

static void xmusic_free(void *context, void *pointer)
{
	if (!pointer) return;
	XMusicHeader *header = (XMusicHeader *)pointer - 1;
	__atomic_fetch_sub(&((XMusicHeap *)context)->live, (uint32_t)header->bytes, __ATOMIC_RELAXED);
	free(header);
}
#endif
