/* avp360: o dispositivo Xenos por baixo do Direct3D 7 do d3d.ren (ver xdev.h). Mesmo esquema do xenos_gl.c do AvP1:
 * anel de vertices de 3 quadros na memoria da GPU, cor e profundidade na eDRAM em 1280x720, resolve para a tela no
 * fim do quadro, texturas liberadas so depois que a GPU passa da fence do ultimo uso. */
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include <xsdk/gpu.h>
#include <xsdk/kernel.h>
#include <xsdk/log.h>
#include <xsdk/present.h>
#include <xsdk/shader.h>
#include <xsdk/texture.h>

#include "avp2_shaders.h"
#include "xdev.h"

enum {
	SCREEN_W = 1280,
	SCREEN_H = 720,
	MAX_TEXTURES = 8192,
	RING_SEGMENTS = 3,
	RING_SEGMENT_BYTES = 4 << 20,
	VERTEX_BYTES = sizeof(XDevVertex),
	PENDING_FREES = 4096,
};

/* Cache de texturas: o handle (indice) vale enquanto a superficie existir; a memoria da GPU (tex) pode ser despejada
 * (resident = false) quando falta memoria e e refeita sob demanda pelo dono, que ainda guarda os pixels. */
typedef struct {
	XsdkTexture tex;
	bool used, resident, needs_invalidate, gpu_read;
	uint32_t read_fence;
	uint32_t format, width, height, levels, last_frame;
} XTex;

static struct {
	bool open, offscreen, in_frame;
	uint32_t present_w, present_h, frame_address;
	XsdkTexture offscreen_tex;
	XsdkShader vs, ps[XDEV_SHADERS];
	pthread_t thread;
	uint32_t depth_tile;

	XTex textures[MAX_TEXTURES];
	uint32_t next_tex, tex_high;	/* maior indice ja usado */
	XsdkTexture white;
	XsdkSamplerState white_sampler;

	volatile uint32_t *ring;
	uint32_t ring_address;
	uint32_t segment, segment_used;
	uint32_t segment_fence[RING_SEGMENTS];

	struct { XsdkTexture tex; uint32_t fence, frame; bool open; } pending[PENDING_FREES];
	uint32_t pending_count;

	uint32_t frames, draws, asked;
} g;

static XDevPerf s_perf;
static uint32_t s_upload_bytes;
static uint64_t perf_us(void)
{
	struct timeval t;
	gettimeofday(&t, NULL);
	return (uint64_t)t.tv_sec * 1000000u + (uint32_t)t.tv_usec;
}

static bool wait_gpu(uint32_t fence, uint32_t timeout)
{
	const uint64_t start = perf_us();
	const NTSTATUS status = xsdk_gpu_wait(fence, timeout);
	s_perf.gpu_wait_us += (uint32_t)(perf_us() - start);
	return NT_SUCCESS(status);
}

void xdev_perf_read(XDevPerf *out)
{
	*out = s_perf;
	out->upload_kb = s_upload_bytes >> 10;
	s_upload_bytes = 0;
	memset(&s_perf, 0, sizeof s_perf);
}

void xdev_log(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	xsdk_log_write("avp2 render: %s", line);
}

/* O que ja esta nos registradores da GPU neste quadro: reenviar os mesmos estados custa CPU e quebra o lote da GPU. */
static struct {
	bool shader_set, states_set, vs_set, ps_set, samplers_set[2];
	uint32_t shader;
	XDevState st;
	uint32_t address[2];
} s_now;

/* ---- texturas ---- */

/* Contabilidade das texturas (bytes vivos, contagem, bytes esperando a GPU) para o log de memoria. */
static uint32_t s_tex_bytes, s_tex_count, s_pend_bytes;
void xdev_tex_stats(uint32_t *bytes, uint32_t *count, uint32_t *pending_bytes)
{
	*bytes = s_tex_bytes; *count = s_tex_count; *pending_bytes = s_pend_bytes;
}

/* A memoria da GPU vem do kernel em paginas de 64 KB, e quase toda textura do jogo tem 4 a 16 KB: as pequenas dividem
 * pedacos de 1 MB, em paginas de 4 KB (o alinhamento que o Xenos pede). */
enum { PAGE = 4096, CHUNK_PAGES = 256, CHUNK_BYTES = PAGE * CHUNK_PAGES, MAX_CHUNKS = 256, SMALL_PAGES = 64 };
static struct { volatile uint32_t *mem; uint32_t address, free_pages; uint8_t used[CHUNK_PAGES]; } s_chunk[MAX_CHUNKS];
static uint32_t s_gpu_bytes;	/* o que as texturas tomaram do kernel */

static int chunk_take(uint32_t c, uint32_t pages)
{
	if (!s_chunk[c].mem || s_chunk[c].free_pages < pages)
		return -1;
	for (uint32_t i = 0, run = 0; i < CHUNK_PAGES; i++) {
		run = s_chunk[c].used[i] ? 0 : run + 1;
		if (run == pages) {
			memset(s_chunk[c].used + i + 1 - pages, 1, pages);
			s_chunk[c].free_pages -= pages;
			return (int)(i + 1 - pages);
		}
	}
	return -1;
}

static NTSTATUS tex_create(XsdkTexture *t, uint32_t format, uint32_t w, uint32_t h, uint32_t levels)
{
	NTSTATUS st = xsdk_texture_init(t, format, w, h, levels, true);
	if (!NT_SUCCESS(st))
		return st;
	const uint32_t pages = (t->size_bytes + PAGE - 1) / PAGE;
	if (pages <= SMALL_PAGES) {
		uint32_t empty = MAX_CHUNKS;
		for (uint32_t c = 0; c < MAX_CHUNKS; c++) {
			if (!s_chunk[c].mem) {
				if (empty == MAX_CHUNKS)
					empty = c;
				continue;
			}
			const int at = chunk_take(c, pages);
			if (at >= 0) {
				xsdk_texture_attach(t, s_chunk[c].mem + (uint32_t)at * (PAGE / 4));
				return STATUS_SUCCESS;
			}
		}
		if (empty < MAX_CHUNKS && (s_chunk[empty].mem = xsdk_gpu_alloc(CHUNK_BYTES)) != NULL) {
			s_chunk[empty].address = xsdk_gpu_address(s_chunk[empty].mem);
			s_chunk[empty].free_pages = CHUNK_PAGES;
			memset(s_chunk[empty].used, 0, CHUNK_PAGES);
			s_gpu_bytes += CHUNK_BYTES;
			xsdk_texture_attach(t, s_chunk[empty].mem + (uint32_t)chunk_take(empty, pages) * (PAGE / 4));
			return STATUS_SUCCESS;
		}
	}
	volatile uint32_t *mem = xsdk_gpu_alloc(t->size_bytes);
	if (!mem)
		return STATUS_NO_MEMORY;
	s_gpu_bytes += (t->size_bytes + 0xffff) & ~0xffffu;
	xsdk_texture_attach(t, mem);
	return STATUS_SUCCESS;
}

static void tex_destroy(XsdkTexture *t)
{
	for (uint32_t c = 0; c < MAX_CHUNKS; c++) {
		if (!s_chunk[c].mem || t->address - s_chunk[c].address >= CHUNK_BYTES)
			continue;
		const uint32_t pages = (t->size_bytes + PAGE - 1) / PAGE;
		memset(s_chunk[c].used + (t->address - s_chunk[c].address) / PAGE, 0, pages);
		s_chunk[c].free_pages += pages;
		if (s_chunk[c].free_pages == CHUNK_PAGES) {	/* vazio: devolve ao sistema */
			xsdk_gpu_free(s_chunk[c].mem);
			s_chunk[c].mem = NULL;
			s_gpu_bytes -= CHUNK_BYTES;
		}
		memset(t, 0, sizeof *t);
		return;
	}
	s_gpu_bytes -= (t->size_bytes + 0xffff) & ~0xffffu;
	xsdk_texture_free(t);
}

/* FREE_OLD guarda por alguns quadros as ja livres, para tex_alloc reaproveitar (filmes e texturas que mudam sempre). */
enum { FREE_OLD, FREE_DONE, FREE_ALL };
static void free_pending(int mode)
{
	uint32_t keep = 0;
	for (uint32_t i = 0; i < g.pending_count; i++) {
		/* open: ainda sem fence (a do fim deste quadro) */
		if (mode == FREE_ALL || (!g.pending[i].open && (mode == FREE_DONE || g.pending[i].frame + 8 < g.frames) &&
			xsdk_gpu_fence_done(g.pending[i].fence))) {
			s_pend_bytes -= g.pending[i].tex.size_bytes;
			tex_destroy(&g.pending[i].tex);
		}
		else
			g.pending[keep++] = g.pending[i];
	}
	g.pending_count = keep;
}

static void batch_flush(void);
static bool defer_free(XsdkTexture *tex)
{
	batch_flush();	/* o lote pode usar esta textura: ele entra na fila da GPU antes da fence que a libera */
	if (g.pending_count == PENDING_FREES) {
		if (!wait_gpu(xsdk_gpu_fence(), 1000))
			return false;
		free_pending(FREE_ALL);
	}
	s_tex_bytes -= tex->size_bytes; s_tex_count--; s_pend_bytes += tex->size_bytes;
	g.pending[g.pending_count].tex = *tex;
	g.pending[g.pending_count].open = true;	/* xdev_present poe a fence: uma por textura solta eram envios a toa */
	g.pending[g.pending_count].frame = g.frames;
	g.pending_count++;
	memset(tex, 0, sizeof *tex);
	s_now.samplers_set[0] = s_now.samplers_set[1] = false;	/* a proxima textura pode cair no mesmo endereco */
	/* No loading quase nao ha quadros, e a fence so viria no fim de um: 100 MB ficavam presos. Uma fence a cada 4 MB. */
	static uint32_t s_unfenced, s_frame;
	if (s_frame != g.frames) {
		s_frame = g.frames;
		s_unfenced = 0;
	}
	s_unfenced += g.pending[g.pending_count - 1].tex.size_bytes;
	if (s_unfenced > (4u << 20)) {
		const uint32_t fence = xsdk_gpu_fence();
		for (uint32_t i = 0; i < g.pending_count; i++)
			if (g.pending[i].open) {
				g.pending[i].open = false;
				g.pending[i].fence = fence;
			}
		s_unfenced = 0;
		/* Um quadro so pode refazer milhares (mapas de luz animados): a GPU precisa andar para a memoria voltar. */
		static uint32_t s_last_fence;
		if (s_pend_bytes > (16u << 20) && s_last_fence)
			wait_gpu(s_last_fence, 1000);
		s_last_fence = fence;
		free_pending(s_pend_bytes > (12u << 20) ? FREE_DONE : FREE_OLD);
	}
	return true;
}

static uint32_t gpu_format(uint32_t f)
{
	switch (f) {
	case XDEV_FMT_DXT1: return XSDK_FORMAT_DXT1;
	case XDEV_FMT_DXT3: return XSDK_FORMAT_DXT3;
	case XDEV_FMT_DXT5: return XSDK_FORMAT_DXT5;
	case XDEV_FMT_RGB565: return XSDK_FORMAT_R5G6B5;
	case XDEV_FMT_ARGB1555: return XSDK_FORMAT_A1R5G5B5;
	case XDEV_FMT_ARGB4444: return XSDK_FORMAT_A4R4G4B4;
	}
	return XSDK_FORMAT_A8R8G8B8;
}

/* Orcamento do cache: no maximo TEX_BUDGET_BYTES de texturas residentes, e sempre sobrando TEX_HEADROOM_BYTES de
 * memoria livre do titulo (o heap do jogo cresce por sbrk e precisa de paginas livres). */
enum {
	TEX_BUDGET_BYTES = 160 << 20,	/* a folga abaixo e que manda; e a falta de memoria despeja (xmem.c) */
	TEX_HEADROOM_BYTES = 64 << 20,
};
static uint32_t s_evictions, s_restores;

uint32_t xdev_free_title_bytes(void)
{
	MM_QUERY_STATISTICS_RESULT ms = { .size = sizeof ms };
	if (!NT_SUCCESS(MmQueryStatistics(&ms)))
		return 0xffffffffu;
	return ms.title.available_pages * 4096u;
}

/* Despeja a textura residente menos usada ha mais tempo (nenhuma usada neste quadro nem no anterior). */
static bool evict_one(void)
{
	uint32_t best = 0, best_frame = 0xffffffffu;
	for (uint32_t i = 1; i <= g.tex_high; i++) {
		const XTex *t = &g.textures[i];
		if (t->used && t->resident && t->last_frame + 2 <= g.frames && t->last_frame < best_frame) {
			best = i;
			best_frame = t->last_frame;
		}
	}
	if (!best)
		return false;
	if (!defer_free(&g.textures[best].tex))
		return false;
	g.textures[best].resident = false;
	s_evictions++;
	return true;
}

/* Abre espaco para need bytes: respeita o orcamento e a folga de memoria livre; devolve false se nao deu. */
static bool make_room(uint32_t need)
{
	free_pending(FREE_OLD);
	for (uint32_t guard = 0; guard < 4096; guard++) {
		bool over = s_tex_bytes + need > TEX_BUDGET_BYTES;
		if (!over && (guard > 0 || (s_tex_count & 15) == 0)) {
			uint32_t fr = xdev_free_title_bytes();
			over = fr < TEX_HEADROOM_BYTES + need;
		}
		if (!over)
			return true;
		if (guard == 0 && g.pending_count) {
			free_pending(FREE_DONE);
			continue;
		}
		if (!evict_one()) {
			if (g.pending_count) {	/* ainda ha memoria presa esperando a GPU */
				if (wait_gpu(xsdk_gpu_fence(), 1000))
					free_pending(FREE_ALL);
				continue;
			}
			return false;
		}
	}
	return false;
}

static int s_allocating;
uint32_t xdev_release_memory(uint32_t bytes)
{
	if (!g.open || s_allocating || !pthread_equal(pthread_self(), g.thread))
		return 0;
	/* Conta o que voltou para o sistema, nao o que saiu dos pedacos de 1 MB. */
	const uint32_t before = s_gpu_bytes;
	for (bool more = true; more && before - s_gpu_bytes < bytes;) {
		uint32_t out = s_pend_bytes;
		while (out < bytes) {
			const uint32_t was = s_tex_bytes;
			if (!(more = evict_one()))
				break;
			out += was - s_tex_bytes;
		}
		if (!g.pending_count)
			break;
		if (wait_gpu(xsdk_gpu_fence(), 1000))
			free_pending(FREE_ALL);
	}
	return before - s_gpu_bytes;
}

static bool tex_alloc_memory(uint32_t i);
static bool tex_alloc(uint32_t i)
{
	s_allocating++;
	const bool ok = tex_alloc_memory(i);
	s_allocating--;
	return ok;
}

static bool tex_alloc_memory(uint32_t i)
{
	XTex *t = &g.textures[i];
	for (uint32_t p = 0; p < g.pending_count; p++) {
		const XsdkTexture *o = &g.pending[p].tex;
		if (o->width == t->width && o->height == t->height && o->levels == t->levels &&
			o->format == gpu_format(t->format) && !g.pending[p].open && xsdk_gpu_fence_done(g.pending[p].fence)) {
			t->tex = *o;
			s_pend_bytes -= t->tex.size_bytes;
			s_tex_bytes += t->tex.size_bytes;
			s_tex_count++;
			t->resident = true;
			t->needs_invalidate = false;
			t->last_frame = g.frames;
			g.pending[p] = g.pending[--g.pending_count];
			return true;
		}
	}
	const uint32_t est = t->width * t->height * (t->format == XDEV_FMT_ARGB8 ? 4 : t->format >= XDEV_FMT_RGB565 ? 2 : 1) * 4 / 3;
	make_room(est);
	NTSTATUS st = tex_create(&t->tex, gpu_format(t->format), t->width, t->height, t->levels);
	for (int retry = 0; !NT_SUCCESS(st) && retry < 64; retry++) {	/* falhou mesmo assim: despeja mais e tenta de novo */
		int out = 0;
		while (out < 8 && evict_one())
			out++;
		if (!out && !g.pending_count)
			break;
		if (!wait_gpu(xsdk_gpu_fence(), 1000))
			break;
		free_pending(FREE_ALL);
		st = tex_create(&t->tex, gpu_format(t->format), t->width, t->height, t->levels);
	}
	if (!NT_SUCCESS(st)) {
		xdev_log("textura %ux%u (%u niveis, formato %u) falhou: 0x%08X (vivas=%u, %u KB; pendentes %u KB)", t->width, t->height,
			t->levels, t->format, (unsigned)st, s_tex_count, s_tex_bytes / 1024, s_pend_bytes / 1024);
		return false;
	}
	t->resident = true;
	t->needs_invalidate = false;
	t->last_frame = g.frames;
	s_tex_bytes += t->tex.size_bytes;
	s_tex_count++;
	return true;
}

uint32_t xdev_tex_create(uint32_t format, uint32_t width, uint32_t height, uint32_t levels)
{
	if (!g.open || width == 0 || height == 0)
		return 0;
	for (uint32_t n = 0; n < MAX_TEXTURES - 1; n++) {
		uint32_t i = 1 + (g.next_tex + n) % (MAX_TEXTURES - 1);
		if (g.textures[i].used || g.textures[i].resident)
			continue;
		XTex *t = &g.textures[i];
		t->format = format; t->width = width; t->height = height; t->levels = levels ? levels : 1;
		if (!tex_alloc(i))
			return 0;
		t->gpu_read = false;
		t->read_fence = 0;
		t->used = true;
		static uint32_t created, last_report_frame;
		if ((++created % 200) == 0 && (created == 200 || g.frames - last_report_frame >= 600)) {
			last_report_frame = g.frames;
			MM_QUERY_STATISTICS_RESULT ms = { .size = sizeof ms };
			MmQueryStatistics(&ms);
#if defined(AVP2_HEAPPROF)
			uint32_t pc[8] = { 0 }, *fr = (uint32_t *)__builtin_frame_address(0);
			for (int k = 0; k < 8 && fr[0] > (uint32_t)fr; k++) {
				fr = (uint32_t *)fr[0];
				pc[k] = fr[1];
			}
			xdev_log("quem: %ux%u f%u %08x %08x %08x %08x %08x %08x %08x %08x", width, height, format, (unsigned)pc[0],
				(unsigned)pc[1], (unsigned)pc[2], (unsigned)pc[3], (unsigned)pc[4], (unsigned)pc[5], (unsigned)pc[6], (unsigned)pc[7]);
#endif
			xdev_log("mem: GPU %u KB; %u texturas residentes = %u KB (pendentes %u KB; despejos %u, refeitas %u); titulo livre=%u KB heap=%u KB",
				s_gpu_bytes / 1024, s_tex_count, s_tex_bytes / 1024, s_pend_bytes / 1024, s_evictions, s_restores,
				ms.title.available_pages * 4,
				ms.title.heap_pages * 4);
		}
		g.next_tex = i;
		if (i > g.tex_high)
			g.tex_high = i;
		return i;
	}
	xdev_log("acabaram as texturas (%u)", MAX_TEXTURES);
	return 0;
}

/* true se a textura ainda esta na memoria da GPU (e a marca como usada agora). */
bool xdev_tex_touch(uint32_t tex)
{
	if (tex == 0 || tex >= MAX_TEXTURES || !g.textures[tex].used || !g.textures[tex].resident)
		return false;
	g.textures[tex].last_frame = g.frames;
	return true;
}

/* Refaz a memoria da GPU de uma textura despejada; o dono envia os niveis de novo com xdev_tex_upload. */
bool xdev_tex_restore(uint32_t tex)
{
	if (tex == 0 || tex >= MAX_TEXTURES || !g.textures[tex].used)
		return false;
	if (g.textures[tex].resident)
		return true;
	if (!tex_alloc(tex))
		return false;
	g.textures[tex].gpu_read = false;
	g.textures[tex].read_fence = 0;
	s_restores++;
	return true;
}

bool xdev_tex_upload(uint32_t tex, uint32_t level, const void *data, uint32_t row_bytes)
{
	if (tex == 0 || tex >= MAX_TEXTURES || !g.textures[tex].used || !g.textures[tex].resident || !data ||
		level >= g.textures[tex].levels || level >= 32 || !row_bytes)
		return false;
	/* A queued batch still references the old pixels. Submit it before
	 * changing CPU-visible texture memory, then wait for outstanding readers.
	 * Cache invalidation alone does not synchronize CPU writes with the GPU. */
	batch_flush();
	XTex *entry = &g.textures[tex];
	if (entry->gpu_read || (entry->read_fence && !xsdk_gpu_fence_done(entry->read_fence))) {
		if (!wait_gpu(xsdk_gpu_fence(), 1000))
			return false;
		/* The fence covers all submitted draws, not only this texture. */
		for (uint32_t i = 1; i <= g.tex_high; ++i) {
			g.textures[i].gpu_read = false;
			g.textures[i].read_fence = 0;
		}
	}
	if (level < 32 && level < g.textures[tex].levels) {
		uint32_t rows = g.textures[tex].height >> level;
		if (!rows) rows = 1;
		if (g.textures[tex].format >= XDEV_FMT_DXT1 && g.textures[tex].format <= XDEV_FMT_DXT5)
			rows = (rows + 3) / 4;
		s_perf.uploads++;
		s_upload_bytes += row_bytes * rows;
	}
	xsdk_texture_upload(&g.textures[tex].tex, level, data, row_bytes);
	g.textures[tex].needs_invalidate = true;
	return true;
}

// Upload all mip levels before one cache invalidation at first use, including when the sampler is already bound.
static void texture_ready(uint32_t tex)
{
	if (!tex || tex >= MAX_TEXTURES || !g.textures[tex].used || !g.textures[tex].resident ||
		!g.textures[tex].needs_invalidate)
		return;
	__asm__ volatile("sync" ::: "memory");
	xsdk_gpu_invalidate(g.textures[tex].tex.address, g.textures[tex].tex.size_bytes);
	g.textures[tex].needs_invalidate = false;
	s_perf.texture_invalidates++;
}

static unsigned retired_textures;

void xdev_tex_free(uint32_t tex)
{
	if (tex == 0 || tex >= MAX_TEXTURES || !g.textures[tex].used)
		return;
	XTex *entry = &g.textures[tex];
	if (entry->resident) {
		if (defer_free(&entry->tex))
			entry->resident = false;
		else
			++retired_textures;
	}
	entry->used = false;
}

static void retry_retired_textures(void)
{
	for (uint32_t i = 1; i <= g.tex_high && retired_textures && g.pending_count < PENDING_FREES; ++i) {
		XTex *entry = &g.textures[i];
		if (entry->used || !entry->resident)
			continue;
		if (!defer_free(&entry->tex))
			break;
		entry->resident = false;
		--retired_textures;
	}
}

/* ---- quadro ---- */


static void begin_frame(void)
{
	if (g.in_frame)
		return;
	const uint32_t next_segment = (g.segment + 1) % RING_SEGMENTS;
	if (g.segment_fence[next_segment] && !wait_gpu(g.segment_fence[next_segment], 1000))
		return;
	g.frame_address = g.offscreen_tex.address;
	if (!g.offscreen) {
		const uint64_t start = perf_us();
		const NTSTATUS st = xsdk_present_begin(&g.frame_address, 5000);
		s_perf.present_wait_us += (uint32_t)(perf_us() - start);
		if (!NT_SUCCESS(st)) {
			xdev_log("xsdk_present_begin expirou");
			return;
		}
	}
	g.segment = next_segment;
	g.segment_used = 0;
	/* Uma vez por quadro para o segmento todo: por desenho, cada uma fazia a GPU parar e esperar os caches. */
	xsdk_gpu_invalidate(g.ring_address + g.segment * RING_SEGMENT_BYTES, RING_SEGMENT_BYTES);
	memset(&s_now, 0, sizeof s_now);
	free_pending(FREE_OLD);

	xsdk_gpu_set_target_at(SCREEN_W, SCREEN_H, 0, g.depth_tile);
	xsdk_gpu_set_viewport(0.0f, 0.0f, (float)SCREEN_W, (float)SCREEN_H, 0.0f, 1.0f);
	g.in_frame = true;
}

static volatile uint32_t *ring_take(uint32_t bytes, uint32_t *address)
{
	bytes = (bytes + 127u) & ~127u;	/* nenhuma linha de cache da GPU com dois desenhos */
	if (bytes > RING_SEGMENT_BYTES)
		return NULL;
	if (g.segment_used + bytes > RING_SEGMENT_BYTES) {
		xdev_log("anel cheio no quadro %u: esperando a GPU", g.frames);
		if (!wait_gpu(xsdk_gpu_fence(), 1000))
			return NULL;
		g.segment_used = 0;
		xsdk_gpu_invalidate(g.ring_address + g.segment * RING_SEGMENT_BYTES, RING_SEGMENT_BYTES);
	}
	const uint32_t offset = g.segment * RING_SEGMENT_BYTES + g.segment_used;
	g.segment_used += bytes;
	*address = g.ring_address + offset;
	return g.ring + offset / 4;
}

/* Diagnostico (Xenia nao abre o display do xsdk): grava a textura fora da tela em game:\shot_<quadro>.tga.
 * 32 bits ladrilhados do Xenos: mesma formula do XGAddress2DTiledOffset. */
static uint32_t tiled_offset(uint32_t x, uint32_t y, uint32_t width)
{
	const uint32_t log2_bpp = 2;
	width = (width + 31u) & ~31u;
	int32_t macro = (int32_t)(((x >> 5) + (y >> 5) * (width >> 5)) << (log2_bpp + 7));
	int32_t micro = (int32_t)(((x & 7) + ((y & 0xE) << 2)) << log2_bpp);
	int32_t offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + (int32_t)((y & 1) << 4);
	return (uint32_t)(((offset & ~0x1FF) << 3) + ((y & 16) << 7) + ((offset & 0x1C0) << 2) +
		(((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 0x3F));
}

static void dump_frame(unsigned frame)
{
	const uint32_t w = SCREEN_W, h = SCREEN_H, pitch = g.offscreen_tex.pitch ? g.offscreen_tex.pitch : SCREEN_W;
	char name[64];
	snprintf(name, sizeof name, "game:\\shot_%u.tga", frame);
	FILE *f = fopen(name, "wb");
	if (!f) {
		xdev_log("nao consegui criar %s", name);
		return;
	}
	unsigned char hdr[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, (unsigned char)(w & 255), (unsigned char)(w >> 8),
		(unsigned char)(h & 255), (unsigned char)(h >> 8), 32, 0x28 };
	fwrite(hdr, 1, 18, f);
	unsigned char *row = (unsigned char *)malloc(w * 4);
	for (uint32_t y = 0; row && y < h; y++) {
		for (uint32_t x = 0; x < w; x++) {
			uint32_t px = __builtin_bswap32(g.offscreen_tex.texels[tiled_offset(x, y, pitch) / 4]);
			row[x * 4 + 0] = (unsigned char)(px);		/* B */
			row[x * 4 + 1] = (unsigned char)(px >> 8);	/* G */
			row[x * 4 + 2] = (unsigned char)(px >> 16);	/* R */
			row[x * 4 + 3] = 0xFF;
		}
		fwrite(row, 1, w * 4, f);
	}
	free(row);
	fclose(f);
	xdev_log("gravei %s (pitch %u)", name, pitch);
}

int xdev_is_open(void) { return g.open; }

/* Private xsdk ABI (src/gpu_private.h), also used by xsdk_present_end.
 * The offscreen path has no display queue to perform this step. */
typedef struct { uint32_t address, width, height, pitch; } GpuSurface;
extern bool xsdk_gpu_swap(volatile const uint32_t *, uint32_t, uint32_t, GpuSurface *);

static bool captureJaw;
static unsigned captureStart;
void avp360_capture_jaw(void)
{
	if (captureJaw && !captureStart)captureStart=g.frames;
}

void xdev_present(void)
{
	if (!g.open)
		return;
	batch_flush();
	if (retired_textures)
		retry_retired_textures();
	begin_frame();
	if (!g.in_frame)
		return;
	xsdk_gpu_resolve(g.frame_address, g.present_w, g.present_h, 0xff000000);
	if (!g.offscreen)
		xsdk_present_end();
	else if ((g.frames & 7u) == 0) {
		/* Xenia retains draw resources until VdSwap. Bound the batch
		 * without forcing display pacing on every offscreen frame.
		 * Submit before the fence protecting the shared resolve target. */
		GpuSurface shown;
		xsdk_gpu_swap(g.offscreen_tex.texels, SCREEN_W, SCREEN_H, &shown);
	}
	g.segment_fence[g.segment] = xsdk_gpu_fence();
	for (uint32_t i = 1; i <= g.tex_high; ++i)
		if (g.textures[i].gpu_read) {
			g.textures[i].read_fence = g.segment_fence[g.segment];
			g.textures[i].gpu_read = false;
		}
	for (uint32_t i = 0; i < g.pending_count; i++)
		if (g.pending[i].open) {
			g.pending[i].open = false;
			g.pending[i].fence = g.segment_fence[g.segment];
		}
	if (g.offscreen)
		wait_gpu(g.segment_fence[g.segment], 1000);
	g.in_frame = false;
	/* Optional bounded capture around a selected rendered frame. */
	static bool captureRead;
	if (g.offscreen && !captureRead && g.frames >= 1500) {
		captureRead = true;
		FILE *capture = fopen("game:\\capture_burst.txt", "r");
		if (capture) {
			char mode[16];
			if (fscanf(capture, "%15s", mode) == 1) {
				captureJaw = strcmp(mode,"jaw")==0;
				captureStart = captureJaw ? 0 : (unsigned)strtoul(mode,NULL,10);
			}
			if (captureStart < g.frames)
				captureStart = 0;
			fclose(capture);
		}
	}
	if (captureStart && g.frames >= captureStart && g.frames - captureStart <= 240 &&
		(g.frames - captureStart) % 30 == 0)
		dump_frame(g.frames);
	/* So com um arquivo game:\dump_frames.txt ao lado do .xex (teste no Xenia, com --readback_resolve=full). */
	if (g.offscreen && (g.frames == 1500 || (g.frames % 3000 == 0 && g.frames <= 90000))) {
		FILE *flag = fopen("game:\\dump_frames.txt", "rb");
		if (flag) {
			fclose(flag);
			dump_frame(g.frames);
		}
	}
	if (++g.frames % 600 == 1)
		xdev_log("quadro %u: %u desenhos (%u pedidos); anel %u KB", g.frames, g.draws, g.asked, g.segment_used >> 10);
	g.draws = g.asked = 0;
}

/* ---- estados ---- */

/* D3DBLEND_ZERO..D3DBLEND_SRCALPHASAT (1..11) */
static uint32_t blend_factor(uint32_t b)
{
	static const uint32_t map[12] = {
		XSDK_BLEND_ONE, XSDK_BLEND_ZERO, XSDK_BLEND_ONE, XSDK_BLEND_SRC_COLOR, XSDK_BLEND_ONE_MINUS_SRC_COLOR,
		XSDK_BLEND_SRC_ALPHA, XSDK_BLEND_ONE_MINUS_SRC_ALPHA, XSDK_BLEND_DST_ALPHA, XSDK_BLEND_ONE_MINUS_DST_ALPHA,
		XSDK_BLEND_DST_COLOR, XSDK_BLEND_ONE_MINUS_DST_COLOR, XSDK_BLEND_SRC_ALPHA_SATURATE,
	};
	return b < 12 ? map[b] : XSDK_BLEND_ONE;
}

/* D3DCMP_NEVER..D3DCMP_ALWAYS (1..8) e D3DSTENCILOP_KEEP..DECR (1..8) estao na ordem do xsdk, a partir de 1. */
static uint32_t from_one(uint32_t v, uint32_t fallback) { return v >= 1 && v <= 8 ? v - 1 : fallback; }

static void apply_states(const XDevState *s)
{
	XsdkBlend b = {
		.color_source = XSDK_BLEND_ONE, .color_dest = XSDK_BLEND_ZERO, .color_op = XSDK_BLEND_OP_ADD,
		.alpha_source = XSDK_BLEND_ONE, .alpha_dest = XSDK_BLEND_ZERO, .alpha_op = XSDK_BLEND_OP_ADD,
		.write_mask = s->color_write ? XSDK_WRITE_ALL : 0,
	};
	if (s->blend) {
		b.color_source = b.alpha_source = blend_factor(s->src_blend);
		b.color_dest = b.alpha_dest = blend_factor(s->dst_blend);
	}
	XsdkBlendState bs;
	xsdk_gpu_blend_state(&bs, &b);
	xsdk_gpu_set_blend(&bs);

	XsdkDepthStencil d = {
		.depth_test = s->depth_test || s->depth_write,
		.depth_write = s->depth_write,
		.depth_compare = s->depth_test ? from_one(s->depth_func, XSDK_COMPARE_LESS_EQUAL) : XSDK_COMPARE_ALWAYS,
		.stencil_test = s->stencil,
		.stencil_compare = from_one(s->stencil_func, XSDK_COMPARE_ALWAYS),
		.stencil_fail = from_one(s->stencil_fail, XSDK_STENCIL_KEEP),
		.stencil_depth_fail = from_one(s->stencil_zfail, XSDK_STENCIL_KEEP),
		.stencil_pass = from_one(s->stencil_pass, XSDK_STENCIL_KEEP),
		.stencil_reference = s->stencil_ref,
		.stencil_read_mask = s->stencil_mask,
		.stencil_write_mask = s->stencil_write_mask,
	};
	XsdkDepthStencilState ds;
	xsdk_gpu_depth_stencil_state(&ds, &d);
	xsdk_gpu_set_depth_stencil(&ds);

	/* D3DCULL_CCW (o padrao) descarta os triangulos anti-horarios na tela: a frente e a horaria. O vertice volta para o
	 * NDC com y invertido e o viewport do Xenos o desinverte, entao o sentido na tela e o mesmo. */
	XsdkRaster r = {
		.cull = s->cull == 2 || s->cull == 3 ? XSDK_CULL_BACK : XSDK_CULL_NONE,
		.front_clockwise = s->cull == 3,
		.depth_bias = s->depth_bias,
		.depth_bias_slope = 0.0f,
		.fill = s->wireframe ? XSDK_FILL_WIREFRAME : XSDK_FILL_SOLID,
	};
	XsdkRasterState rs;
	xsdk_gpu_raster_state(&rs, &r);
	xsdk_gpu_set_raster(&rs);

	int32_t x0 = s->scissor_x, y0 = s->scissor_y, x1 = s->scissor_x + s->scissor_w, y1 = s->scissor_y + s->scissor_h;
	if (s->scissor_w <= 0 || s->scissor_h <= 0) {
		x0 = y0 = 0;
		x1 = SCREEN_W;
		y1 = SCREEN_H;
	}
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > SCREEN_W) x1 = SCREEN_W;
	if (y1 > SCREEN_H) y1 = SCREEN_H;
	if (x1 < x0) x1 = x0;
	if (y1 < y0) y1 = y0;
	xsdk_gpu_set_scissor((uint32_t)x0, (uint32_t)y0, (uint32_t)(x1 - x0), (uint32_t)(y1 - y0));
}

static void bind_sampler(uint32_t slot, const XDevSampler *s)
{
	if (s->tex == 0 || s->tex >= MAX_TEXTURES || !g.textures[s->tex].used || !g.textures[s->tex].resident) {
		xsdk_gpu_set_texture(slot, &g.white, &g.white_sampler);
		return;
	}
	XsdkSampler sm = {
		.mag_filter = s->mag_linear ? XSDK_FILTER_LINEAR : XSDK_FILTER_POINT,
		.min_filter = s->min_linear ? XSDK_FILTER_LINEAR : XSDK_FILTER_POINT,
		.mip_filter = s->mip_linear ? XSDK_FILTER_LINEAR : XSDK_FILTER_POINT,
		.address_u = s->clamp_u ? XSDK_ADDRESS_CLAMP : XSDK_ADDRESS_WRAP,
		.address_v = s->clamp_v ? XSDK_ADDRESS_CLAMP : XSDK_ADDRESS_WRAP,
		.max_anisotropy = s->max_aniso > 1 ? s->max_aniso : 0,
		.lod_bias = s->lod_bias,
		.level_count = s->mip_on ? 0 : 1,
	};
	XsdkSamplerState ss;
	xsdk_texture_sampler_state(&ss, &sm);
	xsdk_gpu_set_texture(slot, &g.textures[s->tex].tex, &ss);
}

/* Interface em 16:9 sem distorcer: para o jogo a tela 2D tem XDEV_UI_W x XDEV_UI_H (853x480, 16:9 com a altura para a
 * qual a interface foi feita) e tudo que o motor desenha nela (xdev_ui 1, winclientde_impl.cpp) cresce 1,5x por igual.
 * O jogo prende o HUD as bordas dessa tela e centraliza os menus nela; o 3D nunca passa por aqui. */
static int g_ui;
static void batch_flush(void);
void xdev_ui(int on)
{
	if (on != g_ui)
		batch_flush();	/* a escala da interface e aplicada no envio */
	g_ui = on;
}

static XDevFillFn g_fill;
void xdev_set_fill(XDevFillFn fn) { g_fill = fn; }
int xdev_fill_screen(int x0, int y0, int x1, int y1, uint32_t rgb)
{
	if (!g_fill || !g.open)
		return 0;
	g_fill(x0, y0, x1, y1, rgb);
	return 1;
}

/* O jogo desenha em x - 0,5 (o centro do pixel no Direct3D 7 fica no inteiro): a escala vale para a borda de verdade. */
static float ui_scale(float v, float scale)
{
	return v > -0.5f && v <= 0.0f ? -0.5f : (v + 0.5f) * scale - 0.5f;
}

static int ui_scale_verts(const XDevVertex *verts, uint32_t count, XDevVertex *out)
{
	if (!g_ui || count > 64)
		return 0;
	for (uint32_t i = 0; i < count; i++) {
		out[i] = verts[i];
		out[i].x = ui_scale(verts[i].x, (float)SCREEN_W / XDEV_UI_W);
		out[i].y = ui_scale(verts[i].y, (float)SCREEN_H / XDEV_UI_H);
	}
	return 1;
}

static const struct { const XsdkBuiltShader *built; uint32_t registers, textures; } s_shaders[XDEV_SHADERS] = {
	{ &tl_frag, TL_FRAG_PUSH_REGISTERS, 2 },
	{ &tl1_frag, TL1_FRAG_PUSH_REGISTERS, 1 },
	{ &tl1k_frag, TL1K_FRAG_PUSH_REGISTERS, 1 },
	{ &tl2_frag, TL2_FRAG_PUSH_REGISTERS, 2 },
	{ &tl2k_frag, TL2K_FRAG_PUSH_REGISTERS, 2 },
};
_Static_assert(TL_FRAG_PUSH == 0 && TL1_FRAG_PUSH == 0 && TL1K_FRAG_PUSH == 0 && TL2_FRAG_PUSH == 0 && TL2K_FRAG_PUSH == 0,
	"as constantes comecam em c0");
_Static_assert(TL_FRAG_SAMPLER_0_0 == 0 && TL1_FRAG_SAMPLER_0_0 == 0 && TL1K_FRAG_SAMPLER_0_0 == 0 &&
	TL2_FRAG_SAMPLER_0_0 == 0 && TL2K_FRAG_SAMPLER_0_0 == 0 && TL_FRAG_SAMPLER_0_1 == 1 && TL2_FRAG_SAMPLER_0_1 == 1 &&
	TL2K_FRAG_SAMPLER_0_1 == 1, "amostrador n na unidade n");

uint32_t xdev_frame(void) { return g.frames; }

/* ---- lote ---- */
enum { BATCH_VERTS = 4096, BATCH_INDICES = 12288 };
static XDevVertex s_bv[BATCH_VERTS] __attribute__((aligned(128)));
static uint16_t s_bi[BATCH_INDICES] __attribute__((aligned(128)));
static uint32_t s_bvn, s_bin;
static XDevState s_bstate;
static void draw_now(const XDevState *state, uint32_t prim, const XDevVertex *verts, uint32_t count, const uint16_t *indices,
	uint32_t nindices);

static void batch_flush(void)
{
	if (!s_bin) {
		s_bvn = 0;
		return;
	}
	const uint32_t vn = s_bvn, in = s_bin;
	s_bvn = s_bin = 0;	/* antes: draw_now pode voltar aqui */
	draw_now(&s_bstate, XDEV_PRIM_TRIANGLES, s_bv, vn, s_bi, in);
}

XDevVertex *xdev_batch(const XDevState *state, uint32_t prim, uint32_t count, const uint16_t *indices, uint32_t nindices)
{
	if (state) {
		batch_flush();
		s_bstate = *state;
	}
	if (!g.open || g_ui || count < 3 || count > 1024)
		return NULL;
	const uint32_t n = indices ? nindices : count;
	uint32_t need;
	if (prim == XDEV_PRIM_TRIANGLES)
		need = n - n % 3;
	else if (prim == XDEV_PRIM_TRIANGLE_FAN || prim == XDEV_PRIM_TRIANGLE_STRIP)
		need = n >= 3 ? (n - 2) * 3 : 0;
	else
		return NULL;
	if (!need || need > BATCH_INDICES / 2)
		return NULL;
	if (s_bvn + count > BATCH_VERTS || s_bin + need > BATCH_INDICES)
		batch_flush();
	const uint32_t base = s_bvn;
	uint16_t *out = s_bi + s_bin;
#define IX(k) (uint16_t)(base + (indices ? indices[k] : (k)))
	if (prim == XDEV_PRIM_TRIANGLES)
		for (uint32_t i = 0; i < need; i++)
			*out++ = IX(i);
	else if (prim == XDEV_PRIM_TRIANGLE_FAN)
		for (uint32_t i = 2; i < n; i++, out += 3) {
			out[0] = IX(0); out[1] = IX(i - 1); out[2] = IX(i);
		}
	else
		for (uint32_t i = 2; i < n; i++, out += 3) {	/* os impares vem com o sentido trocado */
			out[0] = IX(i & 1 ? i - 1 : i - 2); out[1] = IX(i & 1 ? i - 2 : i - 1); out[2] = IX(i);
		}
#undef IX
	s_bvn += count;
	s_bin += need;
	g.asked++;
	return s_bv + base;
}

void xdev_draw(const XDevState *state, uint32_t prim, const XDevVertex *verts, uint32_t count, const uint16_t *indices,
	uint32_t nindices)
{
	batch_flush();
	g.asked++;
	draw_now(state, prim, verts, count, indices, nindices);
}

static void draw_now(const XDevState *state, uint32_t prim, const XDevVertex *verts, uint32_t count, const uint16_t *indices,
	uint32_t nindices)
{
	XDevVertex scaled[64];
	if (!g.open || !verts || count == 0 || (indices && nindices == 0))
		return;
	if (ui_scale_verts(verts, count, scaled))
		verts = scaled;
	/* D3DPT_TRIANGLESTRIP/FAN = 5/6; no xsdk TRIANGLE_FAN = 5 e TRIANGLE_STRIP = 6. */
	if (prim == XDEV_PRIM_TRIANGLE_STRIP)
		prim = XSDK_PRIMITIVE_TRIANGLE_STRIP;
	else if (prim == XDEV_PRIM_TRIANGLE_FAN)
		prim = XSDK_PRIMITIVE_TRIANGLE_FAN;
	begin_frame();
	if (!g.in_frame)
		return;

	if (count > RING_SEGMENT_BYTES / VERTEX_BYTES || (indices && nindices > RING_SEGMENT_BYTES / 2))
		return;
	const uint32_t vertex_bytes = (count * VERTEX_BYTES + 127u) & ~127u;
	const uint32_t index_bytes = indices ? (nindices * 2 + 4 + 127u) & ~127u : 0;
	uint32_t vaddr;
	// Reserve both ranges together: wrapping the ring between them can overwrite this draw's vertices.
	volatile uint32_t *v = ring_take(vertex_bytes + index_bytes, &vaddr);
	if (!v) {
		xdev_log("desenho grande demais: %u vertices", count);
		return;
	}
	const uint32_t *src = (const uint32_t *)verts;
	for (uint32_t i = 0; i < count * (VERTEX_BYTES / 4); i++)
		v[i] = src[i];

	uint32_t iaddr = 0;
	if (indices) {
		volatile uint32_t *ix = v + vertex_bytes / 4;
		iaddr = vaddr + vertex_bytes;
		for (uint32_t i = 0; i + 1 < nindices; i += 2)
			ix[i / 2] = (uint32_t)indices[i] << 16 | indices[i + 1];
		if (nindices & 1)
			ix[nindices / 2] = (uint32_t)indices[nindices - 1] << 16;
	}

	const uint32_t shader = state->shader < XDEV_SHADERS ? state->shader : XDEV_SHADER_FULL;
	if (!s_now.shader_set || s_now.shader != shader) {
		xsdk_gpu_set_shaders(&g.vs, &g.ps[shader]);
		if (!s_now.shader_set)
			xsdk_built_shader_set_literals(&tl_vert);
		/* os literais de um shader ficam onde outro tem constantes: troca de shader refaz as duas coisas */
		xsdk_built_shader_set_literals(s_shaders[shader].built);
		s_now.shader_set = true;
		s_now.shader = shader;
		s_now.ps_set = false;
	}
	if (!s_now.vs_set || memcmp(s_now.st.vs, state->vs, sizeof state->vs) != 0) {
		xsdk_gpu_set_vertex_constants(TL_VERT_PUSH, &state->vs[0][0], TL_VERT_PUSH_REGISTERS);
		memcpy(s_now.st.vs, state->vs, sizeof state->vs);
		s_now.vs_set = true;
	}
	const uint32_t ps_registers = s_shaders[shader].registers;
	if (!s_now.ps_set || memcmp(s_now.st.ps, state->ps, ps_registers * 16) != 0) {
		xsdk_gpu_set_pixel_constants(0, &state->ps[0][0], ps_registers);
		memcpy(s_now.st.ps, state->ps, ps_registers * 16);
		s_now.ps_set = true;
	}
	/* blend ... scissor_h: os campos antes de vs */
	if (!s_now.states_set || memcmp(&s_now.st, state, offsetof(XDevState, vs)) != 0) {
		apply_states(state);
		memcpy(&s_now.st, state, offsetof(XDevState, vs));
		s_now.states_set = true;
	}
	for (uint32_t i = 0; i < s_shaders[shader].textures; i++) {
		const XDevSampler *sm = &state->samplers[i];
		/* Preserve the engine's point filter for font atlases. Forcing
		 * bilinear filtering samples adjacent glyphs and creates seams. */
		const uint32_t address = sm->tex && sm->tex < MAX_TEXTURES ? g.textures[sm->tex].tex.address : 0;
		texture_ready(sm->tex);
		if (sm->tex && sm->tex < MAX_TEXTURES)
			g.textures[sm->tex].gpu_read = true;
		if (s_now.samplers_set[i] && s_now.address[i] == address &&
			memcmp(&s_now.st.samplers[i], sm, sizeof *sm) == 0)
			continue;
		bind_sampler(i, sm);
		s_now.st.samplers[i] = *sm;
		s_now.address[i] = address;
		s_now.samplers_set[i] = true;
	}
	xsdk_gpu_set_vertices(0, vaddr, count * VERTEX_BYTES);
	if (indices)
		xsdk_gpu_draw_indexed(prim, iaddr, nindices, false);
	else
		xsdk_gpu_draw(prim, count);
	g.draws++;
}

/* ---- abertura ---- */

static const XsdkVertexElement tl_layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT4, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_COLOR, .format = XSDK_VERTEX_UBYTE4N, .offset_bytes = 16 },
	{ .usage = XSDK_USAGE_TEXCOORD, .usage_index = 0, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 24 },
	{ .usage = XSDK_USAGE_TEXCOORD, .usage_index = 1, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 32 },
	{ .usage = XSDK_USAGE_TEXCOORD, .usage_index = 2, .format = XSDK_VERTEX_UBYTE4N, .offset_bytes = 20 },
};

int xdev_open(uint32_t *width, uint32_t *height)
{
	if (g.open) {
		*width = SCREEN_W;
		*height = SCREEN_H;
		return 1;
	}
	NTSTATUS st = xsdk_gpu_open();
	if (!NT_SUCCESS(st)) {
		xdev_log("xsdk_gpu_open falhou: 0x%08X", (unsigned)st);
		return 0;
	}
	st = xsdk_present_open(XSDK_DISPLAY_720P, 3, 1, &g.present_w, &g.present_h);
	if (!NT_SUCCESS(st)) {
		xdev_log("sem display (0x%08X): desenhando fora da tela", (unsigned)st);
		g.present_w = SCREEN_W;
		g.present_h = SCREEN_H;
		st = xsdk_texture_create(&g.offscreen_tex, XSDK_FORMAT_A8R8G8B8, SCREEN_W, SCREEN_H, 1, true);
		if (!NT_SUCCESS(st))
			return 0;
		xsdk_texture_base_at_corner(&g.offscreen_tex);
		g.offscreen = true;
	}
	st = xsdk_shader_load(&g.vs, tl_vert.container, tl_vert.container_bytes);
	for (uint32_t i = 0; i < XDEV_SHADERS && NT_SUCCESS(st); i++)
		st = xsdk_shader_load(&g.ps[i], s_shaders[i].built->container, s_shaders[i].built->container_bytes);
	if (NT_SUCCESS(st))
		st = xsdk_shader_set_vertex_layout(&g.vs, tl_layout, sizeof tl_layout / sizeof tl_layout[0],
			(const uint32_t[]){ VERTEX_BYTES });
	if (!NT_SUCCESS(st)) {
		xdev_log("shaders falharam: 0x%08X", (unsigned)st);
		return 0;
	}

	g.ring = xsdk_gpu_alloc(RING_SEGMENTS * RING_SEGMENT_BYTES);
	if (!g.ring) {
		xdev_log("sem memoria para o anel de vertices");
		return 0;
	}
	g.ring_address = xsdk_gpu_address(g.ring);

	st = xsdk_texture_create(&g.white, XSDK_FORMAT_A8R8G8B8, 1, 1, 1, false);
	if (!NT_SUCCESS(st))
		return 0;
	g.white.texels[0] = 0xffffffffu;
	xsdk_gpu_invalidate(g.white.address, g.white.size_bytes);
	XsdkSampler s = { .mag_filter = XSDK_FILTER_POINT, .min_filter = XSDK_FILTER_POINT, .mip_filter = XSDK_FILTER_POINT,
		.address_u = XSDK_ADDRESS_CLAMP, .address_v = XSDK_ADDRESS_CLAMP };
	xsdk_texture_sampler_state(&g.white_sampler, &s);

	g.depth_tile = xsdk_gpu_target_tiles(SCREEN_W, SCREEN_H);
	xsdk_gpu_set_depth_clear(1.0f, 0);
	g.thread = pthread_self();
	g.open = true;
	*width = SCREEN_W;
	*height = SCREEN_H;
	xdev_log("Xenos pronto: %ux%u%s", g.present_w, g.present_h, g.offscreen ? " (fora da tela)" : "");
	return 1;
}
