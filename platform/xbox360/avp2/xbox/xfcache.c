/* avp360: ver xfcache.h. */
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "xfcache.h"
#include "xaudio.h"	/* xthread_move, xthread_sleep */

enum {
	BLOCK_SHIFT = 16,
	BLOCK = 1 << BLOCK_SHIFT,
	BLOCKS = 256,		/* 16 MB */
	MIN_BLOCKS = 16,
	MAX_FILES = 48,
	AHEAD = 4,			/* blocos a frente numa leitura sequencial */
	QUEUE = 16,
	HASH_BUCKETS = 1024,
	RETRIES = 6,		/* pendrive engasgado: tenta de novo por ~1 s antes de desistir */
};
enum { EMPTY, LOADING, READY };

typedef struct {
	int file;
	uint32_t index, length, stamp;
	int state;
	uint8_t *data;
	uint16_t next;	/* 1-based index in the hash bucket; zero ends the chain */
	int indexed;
} Block;

typedef struct {
	char path[260];
	int fd, refs;
	uint32_t size;
	uint32_t last_end, streak;	/* leitura sequencial: quantos blocos seguidos ja passou */
	int hint;					/* ultimo bloco usado */
	int io;						/* leituras em andamento sem a trava */
} File;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ready = PTHREAD_COND_INITIALIZER, g_work = PTHREAD_COND_INITIALIZER;
static Block g_blocks[BLOCKS];
static uint16_t g_hash[HASH_BUCKETS];
static int g_count, g_slots, g_started;
static File g_files[MAX_FILES];
static uint32_t g_stamp;
static struct { int file; uint32_t index; } g_queue[QUEUE];
static unsigned g_qr, g_qw;
static uint32_t s_calls, s_disk, s_bytes, s_wait;

static uint32_t now_ms(void)
{
	struct timeval t;
	gettimeofday(&t, NULL);
	return (uint32_t)t.tv_sec * 1000u + (uint32_t)t.tv_usec / 1000u;
}

/* Sem a trava. */
static uint32_t disk_read(int fd, uint32_t offset, void *dst, uint32_t n)
{
	uint32_t done = 0;
	for (int tries = 0; done < n;) {
		const ssize_t r = pread(fd, (uint8_t *)dst + done, n - done, (off_t)(offset + done));
		if (r > 0) {
			done += (uint32_t)r;
			tries = 0;
			continue;
		}
		if (++tries > RETRIES)
			break;
		xthread_sleep(5u << tries);
	}
	return done;
}

/* Daqui para baixo, com a trava, menos onde diz o contrario. */
static unsigned bucket(int file, uint32_t index)
{
	return ((index * 2654435761u) ^ ((unsigned)file * 2246822519u)) & (HASH_BUCKETS - 1);
}

static void unindex(Block *b)
{
	if (!b->indexed)
		return;
	uint16_t *link = &g_hash[bucket(b->file, b->index)];
	const uint16_t id = (uint16_t)(b - g_blocks + 1);
	while (*link && *link != id)
		link = &g_blocks[*link - 1].next;
	if (*link)
		*link = b->next;
	b->indexed = 0;
	b->next = 0;
}

static Block *find(int file, uint32_t index)
{
	Block *h = &g_blocks[g_files[file].hint];
	if (h->state != EMPTY && h->file == file && h->index == index)
		return h;
	for (uint16_t id = g_hash[bucket(file, index)]; id; id = g_blocks[id - 1].next) {
		Block *b = &g_blocks[id - 1];
		if (b->index == index && b->file == file && b->state != EMPTY) {
			g_files[file].hint = id - 1;
			return b;
		}
	}
	return NULL;
}

uint32_t xfc_trim(int all)
{
	uint32_t freed = 0;
	if (pthread_mutex_trylock(&g_lock) != 0)
		return 0;
	const int keep = all || g_count / 2 < MIN_BLOCKS ? MIN_BLOCKS : g_count / 2;
	/* A reader keeps its slot address while the lock is released. Skip busy
	 * slots without pinning every idle block below them. */
	for (int i = g_slots - 1; i >= 0 && g_count > keep; --i) {
		Block *b = &g_blocks[i];
		if (!b->data || b->state == LOADING)
			continue;
		--g_count;
		unindex(b);
		free(b->data);
		b->data = NULL;
		b->state = EMPTY;
		freed += BLOCK;
	}
	while (g_slots && !g_blocks[g_slots - 1].data)
		--g_slots;
	pthread_mutex_unlock(&g_lock);
	return freed;
}

/* Um bloco para reaproveitar, ja marcado como carregando; NULL se todos estao carregando. */
static Block *claim(int file, uint32_t index)
{
	Block *best = NULL;
	for (int i = 0; i < g_slots; i++) {
		Block *b = &g_blocks[i];
		if (!b->data || b->state == LOADING)
			continue;
		if (b->state == EMPTY) {
			best = b;
			break;
		}
		if (!best || (int32_t)(b->stamp - best->stamp) < 0)
			best = b;
	}
	if (best) {
		unindex(best);
		best->file = file;
		best->index = index;
		best->state = LOADING;
		best->stamp = ++g_stamp;
		const unsigned slot = bucket(file, index);
		best->next = g_hash[slot];
		best->indexed = 1;
		g_hash[slot] = (uint16_t)(best - g_blocks + 1);
	}
	return best;
}

/* Solta a trava durante a leitura. */
static int load(Block *b)
{
	File *f = &g_files[b->file];
	const uint32_t offset = b->index << BLOCK_SHIFT;
	const uint32_t want = f->size - offset < BLOCK ? f->size - offset : BLOCK;
	f->io++;
	s_disk++;
	s_bytes += want;
	pthread_mutex_unlock(&g_lock);
	const uint32_t got = disk_read(f->fd, offset, b->data, want);
	pthread_mutex_lock(&g_lock);
	f->io--;
	b->length = got;
	b->state = got == want ? READY : EMPTY;
	pthread_cond_broadcast(&g_ready);
	return got == want;
}

static void *ahead_thread(void *unused)
{
	(void)unused;
	xthread_move(5);
	pthread_mutex_lock(&g_lock);
	for (;;) {
		while (g_qr == g_qw)
			pthread_cond_wait(&g_work, &g_lock);
		const int file = g_queue[g_qr % QUEUE].file;
		const uint32_t index = g_queue[g_qr % QUEUE].index;
		g_qr++;
		if (g_files[file].refs <= 0 || (index << BLOCK_SHIFT) >= g_files[file].size || find(file, index))
			continue;
		Block *b = claim(file, index);
		if (b)
			load(b);
	}
	return NULL;
}

static void start(void)
{
	g_started = 1;
	for (; g_count < BLOCKS; g_count++)
		if (!(g_blocks[g_count].data = (uint8_t *)memalign(128, BLOCK)))
			break;
	if (g_count < MIN_BLOCKS) {
		while (g_count) {
			Block *b = &g_blocks[--g_count];
			free(b->data);
			b->data = NULL;
		}
		g_started = 0;
		return;
	}
	g_slots = g_count;
	pthread_t t;
	if (pthread_create(&t, NULL, ahead_thread, NULL) == 0)
		pthread_detach(t);
	else
		g_started = 2;	/* sem leitura antecipada */
}

int xfc_open(const char *path)
{
	int id = -1;
	pthread_mutex_lock(&g_lock);
	if (!g_started)
		start();
	for (int i = 0; i < MAX_FILES; i++)
		if (g_files[i].refs > 0 && strcasecmp(g_files[i].path, path) == 0) {
			g_files[i].refs++;
			pthread_mutex_unlock(&g_lock);
			return i;
		}
	for (int i = 0; i < MAX_FILES && id < 0; i++)
		if (g_files[i].refs == 0)
			id = i;
	if (id >= 0 && g_count >= MIN_BLOCKS && strlen(path) < sizeof g_files[id].path) {
		struct stat st;
		const int fd = open(path, O_RDONLY);
		if (fd >= 0 && fstat(fd, &st) == 0 && (uint64_t)st.st_size < 0xffff0000u) {
			File *f = &g_files[id];
			memset(f, 0, sizeof *f);
			strcpy(f->path, path);
			f->fd = fd;
			f->size = (uint32_t)st.st_size;
			f->refs = 1;
		}
		else {
			if (fd >= 0)
				close(fd);
			id = -1;
		}
	}
	else
		id = -1;
	pthread_mutex_unlock(&g_lock);
	return id;
}

void xfc_close(int file)
{
	if (file < 0 || file >= MAX_FILES)
		return;
	pthread_mutex_lock(&g_lock);
	File *f = &g_files[file];
	if (f->refs > 1)
		f->refs--;
	else if (f->refs == 1) {
		f->refs = -1;	/* fechando: ninguem mais acha nem reusa */
		while (f->io)
			pthread_cond_wait(&g_ready, &g_lock);
		for (int i = 0; i < g_slots; i++)
			if (g_blocks[i].file == file) {
				unindex(&g_blocks[i]);
				g_blocks[i].state = EMPTY;
			}
		close(f->fd);
		f->refs = 0;
	}
	pthread_mutex_unlock(&g_lock);
}

uint32_t xfc_size(int file) { return file >= 0 && file < MAX_FILES ? g_files[file].size : 0; }

uint32_t xfc_read(int file, uint32_t offset, void *dst, uint32_t n)
{
	if (file < 0 || file >= MAX_FILES)
		return 0;
	uint8_t *out = (uint8_t *)dst;
	pthread_mutex_lock(&g_lock);
	File *f = &g_files[file];
	if (f->refs <= 0 || offset >= f->size) {
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	if (n > f->size - offset)
		n = f->size - offset;
	s_calls++;
	const uint32_t begin = offset, end = offset + n;
	while (offset < end) {
		const uint32_t index = offset >> BLOCK_SHIFT, in = offset & (BLOCK - 1);
		Block *b = find(file, index);
		if (b && b->state == LOADING) {
			const uint32_t t = now_ms();
			pthread_cond_wait(&g_ready, &g_lock);
			s_wait += now_ms() - t;
			continue;	/* pode ter falhado ou ja sido reaproveitado: procura de novo */
		}
		if (!b) {
			const uint32_t t = now_ms();
			/* Varios blocos inteiros fora do cache: direto no destino, numa ida so. */
			uint32_t run = 0;
			if (in == 0 && ((uintptr_t)out & 7) == 0)	/* o kernel le direto no destino: alinhado */
				while (run < ((end - offset) >> BLOCK_SHIFT) && !find(file, index + run))
					run++;
			b = run >= 2 ? NULL : claim(file, index);
			if (b) {
				if (!load(b)) {
					s_wait += now_ms() - t;
					break;
				}
				s_wait += now_ms() - t;
				continue;
			}
			uint32_t want = run ? run << BLOCK_SHIFT : BLOCK - in;	/* run 0 ou 1: todos os blocos em leitura */
			if (want > end - offset)
				want = end - offset;
			f->io++;
			s_disk++;
			s_bytes += want;
			pthread_mutex_unlock(&g_lock);
			const uint32_t got = disk_read(f->fd, offset, out, want);
			pthread_mutex_lock(&g_lock);
			f->io--;
			pthread_cond_broadcast(&g_ready);
			s_wait += now_ms() - t;
			out += got;
			offset += got;
			if (got != want)
				break;
			continue;
		}
		uint32_t part = BLOCK - in;
		if (part > end - offset)
			part = end - offset;
		memcpy(out, b->data + in, part);
		b->stamp = ++g_stamp;
		out += part;
		offset += part;
	}
	/* Sequencial: comeca onde a anterior parou (ou logo depois). Adianta os proximos blocos em segundo plano. */
	/* So depois de atravessar um bloco, e cada vez mais longe: arquivo pequeno (som, textura) nao puxa 256 KB a toa. */
	const uint32_t was = f->last_end ? (f->last_end - 1) >> BLOCK_SHIFT : 0;
	const int follows = begin >= f->last_end && begin - f->last_end <= 256;
	if (!follows)
		f->streak = 0;
	f->last_end = offset;
	if (offset > begin && g_started == 1) {
		const uint32_t cur = (offset - 1) >> BLOCK_SHIFT;
		if (follows && cur != was) {
			f->streak++;
			const uint32_t ahead = f->streak < AHEAD ? f->streak : AHEAD;
			for (uint32_t i = 1; i <= ahead && g_qw - g_qr < QUEUE; i++)
				if (cur + i <= ((f->size - 1) >> BLOCK_SHIFT) && !find(file, cur + i)) {
					g_queue[g_qw % QUEUE].file = file;
					g_queue[g_qw % QUEUE].index = cur + i;
					g_qw++;
				}
			pthread_cond_signal(&g_work);
		}
	}
	pthread_mutex_unlock(&g_lock);
	return offset - begin;
}

void xfc_stats(uint32_t *calls, uint32_t *disk, uint32_t *kb, uint32_t *wait_ms)
{
	pthread_mutex_lock(&g_lock);
	*calls = s_calls;
	*disk = s_disk;
	*kb = s_bytes >> 10;
	*wait_ms = s_wait;
	s_calls = s_disk = s_bytes = s_wait = 0;
	pthread_mutex_unlock(&g_lock);
}
