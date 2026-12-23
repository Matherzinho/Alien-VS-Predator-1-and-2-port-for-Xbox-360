// avp360: see ltdirectmusic_xbox.h.
//
// Threads: the game thread calls the ILTDirectMusicMgr methods; the audio thread renders (avp360_music_mix) and, from
// inside DmPerformance_renderPcm, gets the segment start/end callbacks. AvpMusicLevel::lock guards the command queue;
// it is never held while calling into the performance (which has its own lock and calls back with it held).
// g_RenderLock guards g_pMix: the level the mixer renders, swapped only by InitLevel/TermLevel.
#include "bdefs.h"
#include "ltdirectmusic_xbox.h"
#include "clientmgr.h"
#include "sprite.h"
#include "dsys_interface.h"
#include <pthread.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#define DM_STATIC 1
#include "dmusic.h"
#include "music_heap.h"
#include "../d3d7/xdev.h"
static uint32_t g_MusicCap = 64u << 20;

static XMusicHeap g_MusicHeap = { 0, 0, 0, 64u << 20 };

extern CClientMgr *g_pClientMgr;

namespace
{
enum { MAX_SEGMENTS = 192, MAX_INTENSITY_SEGMENTS = 16, MAX_COMMANDS = MAX_INTENSITY_SEGMENTS + 4, MIX_MAX = 512 };

enum CmdType { CMD_PLAY, CMD_TRANSITION, CMD_LOOP, CMD_CHANGE };
struct Cmd
{
	CmdType type;
	DmSegment *seg;
	int n;	// CMD_LOOP: loops left (-1 = forever); CMD_CHANGE: the intensity
};

struct Intensity
{
	int loops, next, count;
	DmSegment *segs[MAX_INTENSITY_SEGMENTS];
};

struct Transition
{
	LTDMEnactTypes enact;
	DmSegment *seg;
};

struct NamedSegment
{
	char name[64];
	DmSegment *seg;
};
}

struct AvpMusicLevel
{
	char dir[MAX_PATH];
	DmLoader *loader;
	DmPerformance *perf;
	int numIntensities, initialIntensity, initialVolume, volumeOffset;
	Intensity *ints;		// [numIntensities + 1]
	Transition *trans;		// [(numIntensities + 1)^2]
	NamedSegment segments[MAX_SEGMENTS];
	int segmentCount;
	bool loadFailed;
	float gain;

	pthread_mutex_t lock;
	Cmd cmds[MAX_COMMANDS];
	int cmdCount, last;	// last: index of the command last carried out (-1 = none yet)
	int cur;
	DmSegment *pending;	// asked to start at a boundary and not started yet
	bool playing, stopAtEnd;
	volatile bool stopRequest;
};

static pthread_mutex_t g_RenderLock = PTHREAD_MUTEX_INITIALIZER;
static AvpMusicLevel *g_pMix;

// ---------------------------------------------------------------- files (through the engine: .rez or disk)

static void *read_file(const char *name, size_t *len, bool music = false)
{
	FileRef ref;
	ref.m_FileType = FILE_ANYFILE;
	ref.m_pFilename = name;
	ILTStream *s = cf_OpenFile(g_pClientMgr->m_hFileMgr, &ref);
	if (!s)
		return NULL;
	unsigned long n = 0;
	s->GetLen(&n);
	void *buf = music ? xmusic_alloc(&g_MusicHeap, n ? n : 1) : malloc(n ? n : 1);
	if (!buf || s->Read(buf, n) != LT_OK)
	{
		if (music) xmusic_free(&g_MusicHeap, buf); else free(buf);
		s->Release();
		return NULL;
	}
	s->Release();
	*len = n;
	return buf;
}

static const char *base_name(const char *path)
{
	const char *b = path;
	for (const char *p = path; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			b = p + 1;
	return b;
}

static void join(char *out, size_t size, const char *dir, const char *name)
{
	size_t n = strlen(dir);
	snprintf(out, size, "%s%s%s", dir, (n && dir[n - 1] != '\\' && dir[n - 1] != '/') ? "\\" : "", name);
}

// dmusic asks for styles and DLS banks by the file name in their references: the level's music folder first.
static void *resolve(void *ctx, const char *file, size_t *len)
{
	if (__atomic_load_n(&g_MusicHeap.failed, __ATOMIC_RELAXED))
		return NULL;
	AvpMusicLevel *L = (AvpMusicLevel *)ctx;
	char path[MAX_PATH];
	join(path, sizeof path, L->dir, base_name(file));
	void *p = read_file(path, len, true);
	if (!p && !__atomic_load_n(&g_MusicHeap.failed, __ATOMIC_RELAXED))
		p = read_file(file, len, true);
	if (!p)
		fprintf(stderr, "avp360 music: %s %s\n", __atomic_load_n(&g_MusicHeap.failed, __ATOMIC_RELAXED) ?
			"memory limit while reading" : "missing", path);
	return p;
}

static void dm_log(void *, DmLogLevel lvl, const char *msg)
{
	fprintf(stderr, "dmusic(%d): %s\n", (int)lvl, msg);
}

// ---------------------------------------------------------------- command queue (LithTech's, see ltdirectmusic_impl.cpp)

static DmTiming enact_timing(LTDMEnactTypes e)
{
	switch (e)
	{
	case LTDMEnactImmediately: return DmTiming_INSTANT;
	case LTDMEnactNextGrid: return DmTiming_GRID;
	case LTDMEnactNextBeat: return DmTiming_BEAT;
	default: return DmTiming_MEASURE;
	}
}

static Transition *transition(AvpMusicLevel *L, int from, int to)
{
	return &L->trans[from * (L->numIntensities + 1) + to];
}

static void add_cmd(AvpMusicLevel *L, CmdType type, DmSegment *seg, int n)
{
	if (L->cmdCount >= MAX_COMMANDS)
		return;
	Cmd &c = L->cmds[L->cmdCount++];
	c.type = type;
	c.seg = seg;
	c.n = n;
}

// Switches the queue to intensity n (L->lock held). Returns the segment to start now (atEnd: it starts right away at
// the end of the old one) or at *timing (pending), or NULL.
static DmSegment *change_intensity(AvpMusicLevel *L, int n, LTDMEnactTypes start, bool atEnd, DmTiming *timing)
{
	Transition *tr = transition(L, L->cur, n);
	LTDMEnactTypes e = start == LTDMEnactInvalid ? tr->enact : start;
	if (e == LTDMEnactDefault)
		e = LTDMEnactNextMeasure;
	if (!L->playing && !atEnd && e == LTDMEnactNextSegment)
		e = LTDMEnactImmediately;	// nothing playing: no segment end would ever come
	const bool queued = !atEnd && e == LTDMEnactNextSegment;
	Intensity &in = L->ints[n];

	L->cmdCount = 0;
	DmSegment *now = NULL;
	if (tr->seg)
	{
		if (queued)
			add_cmd(L, CMD_TRANSITION, tr->seg, 0);
		else
			now = tr->seg;
	}
	else if (!queued && in.count)
		now = in.segs[0];
	for (int i = 0; i < in.count; i++)
		add_cmd(L, CMD_PLAY, in.segs[i], 0);
	add_cmd(L, CMD_LOOP, NULL, in.loops);
	if (in.next > 0)
		add_cmd(L, CMD_CHANGE, NULL, in.next);

	// The first segment is already on its way, unless a transition plays first (then the queue starts at it).
	L->last = (now && now != tr->seg) ? 0 : -1;
	L->cur = n;
	*timing = enact_timing(e);
	if (now && !atEnd)
		L->pending = now;
	return now;
}

// At the end of a primary segment: what the queue plays next (L->lock held).
static DmSegment *next_from_queue(AvpMusicLevel *L)
{
	int i = L->last + 1;
	for (int guard = 0; i < L->cmdCount && guard < 64; guard++)
	{
		Cmd &c = L->cmds[i];
		switch (c.type)
		{
		case CMD_LOOP:
			if (c.n == 0)
				i++;
			else
			{
				if (c.n > 0)
					c.n--;
				i = c.n == 0 ? i + 1 : 0;
			}
			break;
		case CMD_CHANGE:
			if (c.n == L->cur)
				i = 0;	// same intensity: ChangeIntensity does nothing and the queue starts over
			else
			{
				DmTiming t;
				DmSegment *s = change_intensity(L, c.n, LTDMEnactInvalid, true, &t);
				if (s)
					return s;
				i = L->last + 1;
			}
			break;
		case CMD_PLAY:
			L->last = i;
			return c.seg;
		case CMD_TRANSITION:
		{
			DmSegment *s = c.seg;
			memmove(&L->cmds[i], &L->cmds[i + 1], (L->cmdCount - i - 1) * sizeof(Cmd));
			L->cmdCount--;
			L->last = -1;
			return s;
		}
		}
	}
	L->last = -1;	// ran off the end: next time from the start (the style keeps going meanwhile)
	return NULL;
}

static DmSegment *on_segment(void *ctx, DmSegmentEvent ev, DmSegment *sgt)
{
	AvpMusicLevel *L = (AvpMusicLevel *)ctx;
	DmSegment *next = NULL;
	pthread_mutex_lock(&L->lock);
	if (ev == DmSegmentEvent_START)
	{
		if (sgt == L->pending)
			L->pending = NULL;
		L->playing = true;
	}
	else if (L->pending)
	{
		next = L->pending;	// the old segment ended before the boundary the new one waited for
		L->pending = NULL;
	}
	else if (L->stopAtEnd)
	{
		L->stopAtEnd = false;
		L->playing = false;
		L->stopRequest = true;
	}
	else
		next = next_from_queue(L);
	pthread_mutex_unlock(&L->lock);
	return next;
}

// ---------------------------------------------------------------- control file

static DmSegment *load_segment(AvpMusicLevel *L, const char *name)
{
	for (int i = 0; i < L->segmentCount; i++)
		if (stricmp(L->segments[i].name, name) == 0)
			return L->segments[i].seg;
	if (L->loadFailed || __atomic_load_n(&g_MusicHeap.failed, __ATOMIC_RELAXED) || L->segmentCount >= MAX_SEGMENTS)
		return NULL;
	DmSegment *seg = NULL;
	const DmResult result = DmLoader_getSegment(L->loader, name, &seg);
	if (result != DmResult_SUCCESS || !seg)
	{
		L->loadFailed = result == DmResult_MEMORY_EXHAUSTED ||
			__atomic_load_n(&g_MusicHeap.failed, __ATOMIC_RELAXED);
		dsi_ConsolePrint("Music: can't load segment %s", name);
		return NULL;
	}
	NamedSegment &ns = L->segments[L->segmentCount++];
	strncpy(ns.name, name, sizeof ns.name - 1);
	ns.name[sizeof ns.name - 1] = 0;
	ns.seg = seg;
	return seg;
}

// Splits a control file line into words (';' starts a comment). Returns the word count.
static int words(char *line, char **w, int max)
{
	char *c = strchr(line, ';');
	if (c)
		*c = 0;
	int n = 0;
	for (char *p = line; *p && n < max;)
	{
		while (*p && isspace((unsigned char)*p))
			p++;
		if (!*p)
			break;
		w[n++] = p;
		while (*p && !isspace((unsigned char)*p))
			p++;
		if (*p)
			*p++ = 0;
	}
	return n;
}

// Calls fn for each line of the text (a writable copy per call).
template <typename Fn> static void each_line(const char *text, size_t len, Fn fn)
{
	char line[512];
	size_t i = 0;
	while (i < len)
	{
		size_t n = 0;
		while (i < len && text[i] != '\n' && text[i] != '\r')
		{
			if (n + 1 < sizeof line)
				line[n++] = text[i];
			i++;
		}
		while (i < len && (text[i] == '\n' || text[i] == '\r'))
			i++;
		line[n] = 0;
		char *w[24];
		int count = words(line, w, 24);
		if (count)
			fn(w, count);
	}
}

static void free_level(AvpMusicLevel *L)
{
	if (!L)
		return;
	if (L->perf)
	{
		DmPerformance_setSegmentCallback(L->perf, NULL, NULL);
		DmPerformance_release(L->perf);
	}
	for (int i = 0; i < L->segmentCount; i++)
		DmSegment_release(L->segments[i].seg);
	if (L->loader)
		DmLoader_release(L->loader);
	delete[] L->ints;
	delete[] L->trans;
	pthread_mutex_destroy(&L->lock);
	delete L;
}

// ---------------------------------------------------------------- mixer side

extern "C" void avp360_music_mix(float *left, float *right, int frames)
{
	if (frames > MIX_MAX || pthread_mutex_trylock(&g_RenderLock) != 0)
		return;	// a level is being swapped: skip this block
	AvpMusicLevel *L = g_pMix;
	if (L && L->perf)
	{
		if (L->stopRequest)
		{
			L->stopRequest = false;
			DmPerformance_playSegment(L->perf, NULL, DmTiming_INSTANT);
		}
		static float buf[MIX_MAX * 2];
		memset(buf, 0, frames * 2 * sizeof(float));
		if (DmPerformance_renderPcm(L->perf, buf, (size_t)frames * 2, (DmRenderOptions)(DmRender_FLOAT | DmRender_STEREO)) ==
			DmResult_SUCCESS)
		{
			const float g = L->gain;
			for (int i = 0; i < frames; i++)
			{
				left[i] += buf[2 * i] * g;
				right[i] += buf[2 * i + 1] * g;
			}
		}
	}
	pthread_mutex_unlock(&g_RenderLock);
}

// ---------------------------------------------------------------- ILTDirectMusicMgr

CLTDirectMusicMgr::CLTDirectMusicMgr() : m_bInitialized(false), m_pLevel(NULL) {}

CLTDirectMusicMgr::~CLTDirectMusicMgr() { Term(); }

LTRESULT CLTDirectMusicMgr::Init()
{
	if (!m_bInitialized)
	{
		static bool heapInstalled;
		if (!heapInstalled)
		{
			if (Dm_setHeapAllocator(xmusic_alloc, xmusic_free, &g_MusicHeap) != DmResult_SUCCESS)
				return LT_ERROR;
			heapInstalled = true;
		}
		// Optional local fault-injection fixture, never included in release archives.
		if (FILE *fixture = fopen("game:\\music_budget_kb.txt", "r"))
		{
			unsigned kb = 0;
			if (fscanf(fixture, "%u", &kb) == 1 && kb >= 32 && kb <= 65536)
			{
				g_MusicCap = kb * 1024;
				fprintf(stderr, "avp2 music: TEST budget override %u KB\n", kb);
			}
			fclose(fixture);
		}
		Dm_setLogger(DmLogLevel_ERROR, dm_log, NULL);
		m_bInitialized = true;
	}
	return LT_OK;
}

LTRESULT CLTDirectMusicMgr::Term()
{
	TermLevel();
	m_bInitialized = false;
	return LT_OK;
}

LTRESULT CLTDirectMusicMgr::InitLevel(const char *sWorkingDirectory, const char *sControlFileName, const char *,
	const char *, const char *)
{
	if (!m_bInitialized || !sWorkingDirectory || !sControlFileName)
		return LT_ERROR;
	if (m_pLevel)
		TermLevel();
	__atomic_store_n(&g_MusicHeap.failed, 0, __ATOMIC_RELAXED);
	const uint32_t available = xdev_free_title_bytes();
	g_MusicHeap.limit = xmusic_budget(available, g_MusicCap);
	fprintf(stderr, "avp2 v9 music: %s freeKB=%u budgetKB=%u\n", sWorkingDirectory,
		available >> 10, g_MusicHeap.limit >> 10);
	if (g_MusicHeap.limit == 0)
	{
		fprintf(stderr, "avp2 v9: low memory, skipping level music\n");
		return LT_ERROR;
	}

	char path[MAX_PATH];
	if (strchr(sControlFileName, '\\') || strchr(sControlFileName, '/') || strchr(sControlFileName, ':'))
		strncpy(path, sControlFileName, sizeof path - 1), path[sizeof path - 1] = 0;
	else
		join(path, sizeof path, sWorkingDirectory, sControlFileName);
	size_t len = 0;
	char *text = (char *)read_file(path, &len);
	if (!text)
	{
		dsi_ConsolePrint("Music: can't read control file %s", path);
		return LT_ERROR;
	}

	AvpMusicLevel *L = new AvpMusicLevel;
	if (!L) { free(text); return LT_ERROR; }
	memset(L, 0, sizeof *L);
	if (pthread_mutex_init(&L->lock, NULL) != 0)
	{
		delete L;
		free(text);
		return LT_ERROR;
	}
	strncpy(L->dir, sWorkingDirectory, sizeof L->dir - 1);
	L->last = -1;
	L->gain = 1.0f;

	// First pass: the numbers.
	each_line(text, len, [L](char **w, int n) {
		if (n < 2)
			return;
		if (!stricmp(w[0], "NUMINTENSITIES")) L->numIntensities = atoi(w[1]);
		else if (!stricmp(w[0], "INITIALINTENSITY")) L->initialIntensity = atoi(w[1]);
		else if (!stricmp(w[0], "INITIALVOLUME")) L->initialVolume = atoi(w[1]);
		else if (!stricmp(w[0], "VOLUMEOFFSET")) L->volumeOffset = atoi(w[1]);
	});
	if (L->numIntensities < 1 || L->numIntensities > 64 || DmLoader_create(&L->loader, DmLoader_DOWNLOAD) != DmResult_SUCCESS ||
		DmLoader_addResolver(L->loader, resolve, L) != DmResult_SUCCESS ||
		DmPerformance_create(&L->perf, 48000) != DmResult_SUCCESS)
	{
		dsi_ConsolePrint("Music: control file %s not usable", path);
		free(text);
		free_level(L);
		return LT_ERROR;
	}
	const int N = L->numIntensities;
	L->ints = new Intensity[N + 1];
	if (!L->ints) { free(text); free_level(L); return LT_ERROR; }
	memset(L->ints, 0, sizeof(Intensity) * (N + 1));
	L->trans = new Transition[(N + 1) * (N + 1)];
	if (!L->trans) { free(text); free_level(L); return LT_ERROR; }
	for (int i = 0; i < (N + 1) * (N + 1); i++)
	{
		L->trans[i].enact = LTDMEnactNextMeasure;
		L->trans[i].seg = NULL;
	}

	// Second pass: intensities and transitions (loading their segments, with styles and DLS banks).
	CLTDirectMusicMgr *self = this;
	each_line(text, len, [L, N, self](char **w, int n) {
		if (!stricmp(w[0], "INTENSITY") && n >= 5)
		{
			int i = atoi(w[1]);
			if (i <= 0 || i > N)
				return;
			Intensity &in = L->ints[i];
			in.loops = atoi(w[2]);
			in.next = atoi(w[3]);
			for (int k = 4; k < n && in.count < MAX_INTENSITY_SEGMENTS; k++)
			{
				DmSegment *s = load_segment(L, w[k]);
				if (!s)
					break;
				in.segs[in.count++] = s;
			}
		}
		else if (!stricmp(w[0], "TRANSITION") && n >= 5)
		{
			int from = atoi(w[1]), to = atoi(w[2]);
			LTDMEnactTypes e = self->StringToEnactType(w[3]);
			if (from <= 0 || from > N || to <= 0 || to > N || e == LTDMEnactInvalid)
				return;
			Transition *t = transition(L, from, to);
			t->enact = e;
			t->seg = n >= 6 ? load_segment(L, w[5]) : NULL;
		}
	});
	free(text);
	if (L->loadFailed || __atomic_load_n(&g_MusicHeap.failed, __ATOMIC_RELAXED))
	{
		fprintf(stderr, "avp2 music: bank loading stopped safely (budget=%u KB, live=%u KB); releasing level\n",
			g_MusicHeap.limit >> 10, __atomic_load_n(&g_MusicHeap.live, __ATOMIC_RELAXED) >> 10);
		free_level(L);
		return LT_ERROR;
	}
	fprintf(stderr, "avp2 music: ready; heap=%u KB peak=%u KB limit=%u KB\n",
		__atomic_load_n(&g_MusicHeap.live, __ATOMIC_RELAXED) >> 10,
		__atomic_load_n(&g_MusicHeap.peak, __ATOMIC_RELAXED) >> 10, g_MusicHeap.limit >> 10);

	DmPerformance_setSegmentCallback(L->perf, on_segment, L);
	pthread_mutex_lock(&g_RenderLock);
	g_pMix = L;
	pthread_mutex_unlock(&g_RenderLock);
	m_pLevel = L;
	SetVolume(L->initialVolume);
	dsi_ConsolePrint("Music: %s, %d intensities, %d segments", path, N, L->segmentCount);
	return LT_OK;
}

LTRESULT CLTDirectMusicMgr::TermLevel()
{
	if (!m_pLevel)
		return LT_OK;
	pthread_mutex_lock(&g_RenderLock);
	g_pMix = NULL;
	pthread_mutex_unlock(&g_RenderLock);
	free_level(m_pLevel);
	m_pLevel = NULL;
	return LT_OK;
}

LTRESULT CLTDirectMusicMgr::Play()
{
	if (!m_pLevel)
		return LT_ERROR;
	return ChangeIntensity(m_pLevel->initialIntensity, LTDMEnactImmediately);
}

LTRESULT CLTDirectMusicMgr::Stop(const LTDMEnactTypes nStart)
{
	AvpMusicLevel *L = m_pLevel;
	if (!L)
		return LT_ERROR;
	pthread_mutex_lock(&L->lock);
	L->cmdCount = 0;
	L->last = -1;
	L->cur = 0;
	L->pending = NULL;
	const bool atEnd = nStart == LTDMEnactNextSegment && L->playing;
	L->stopAtEnd = atEnd;
	if (!atEnd)
		L->playing = false;
	pthread_mutex_unlock(&L->lock);
	if (!atEnd)
		DmPerformance_playSegment(L->perf, NULL, enact_timing(nStart));
	return LT_OK;
}

LTRESULT CLTDirectMusicMgr::SetVolume(const long nVolume)
{
	AvpMusicLevel *L = m_pLevel;
	if (!L)
		return LT_ERROR;
	// DirectMusic's master volume: hundredths of a decibel (the game uses -5000..0) plus the level's offset.
	L->gain = powf(10.0f, (float)(nVolume + L->volumeOffset) / 2000.0f);
	return LT_OK;
}

LTRESULT CLTDirectMusicMgr::ChangeIntensity(const int nNewIntensity, const LTDMEnactTypes nStart)
{
	AvpMusicLevel *L = m_pLevel;
	if (!L)
		return LT_ERROR;
	if (nNewIntensity == 0)
	{
		Stop(nStart);
		return LT_ERROR;
	}
	if (nNewIntensity < 0 || nNewIntensity > L->numIntensities)
		return LT_ERROR;
	pthread_mutex_lock(&L->lock);
	if (L->cur == nNewIntensity)
	{
		pthread_mutex_unlock(&L->lock);
		return LT_OK;
	}
	L->stopAtEnd = false;
	DmTiming timing = DmTiming_MEASURE;
	DmSegment *now = change_intensity(L, nNewIntensity, nStart, false, &timing);
	pthread_mutex_unlock(&L->lock);
	if (now)
		DmPerformance_playSegment(L->perf, now, timing);
	return LT_OK;
}

int CLTDirectMusicMgr::GetCurIntensity() { return m_pLevel ? m_pLevel->cur : 0; }
int CLTDirectMusicMgr::GetNumIntensities() { return m_pLevel ? m_pLevel->numIntensities : 0; }
int CLTDirectMusicMgr::GetInitialIntensity() { return m_pLevel ? m_pLevel->initialIntensity : 0; }
int CLTDirectMusicMgr::GetInitialVolume() { return m_pLevel ? m_pLevel->initialVolume : 0; }
int CLTDirectMusicMgr::GetVolumeOffset() { return m_pLevel ? m_pLevel->volumeOffset : 0; }

static const struct { LTDMEnactTypes type; const char *name; } g_EnactNames[] = {
	{ LTDMEnactInvalid, "Invalid" }, { LTDMEnactDefault, "Default" }, { LTDMEnactImmediately, "Immediately" },
	{ LTDMEnactImmediately, "Immediate" }, { LTDMEnactNextBeat, "Beat" }, { LTDMEnactNextMeasure, "Measure" },
	{ LTDMEnactNextGrid, "Grid" }, { LTDMEnactNextSegment, "Segment" },
};

LTDMEnactTypes CLTDirectMusicMgr::StringToEnactType(const char *sName)
{
	if (!sName) return LTDMEnactInvalid;
	for (size_t i = 0; i < sizeof g_EnactNames / sizeof g_EnactNames[0]; i++)
		if (stricmp(sName, g_EnactNames[i].name) == 0) return g_EnactNames[i].type;
	return LTDMEnactInvalid;
}

void CLTDirectMusicMgr::EnactTypeToString(LTDMEnactTypes nType, char *sName)
{
	if (!sName) return;
	for (size_t i = 0; i < sizeof g_EnactNames / sizeof g_EnactNames[0]; i++)
		if (g_EnactNames[i].type == nType) { strcpy(sName, g_EnactNames[i].name); return; }
	strcpy(sName, "Invalid");
}
