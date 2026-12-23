// avp360: the engine's Bink video manager (binkvideomgrimpl.h) on top of bink_ff.c (FFmpeg) instead of Binkw32.dll.
// On-screen videos (the intro logos) decode into a 32-bit offscreen DirectDraw surface of the d3d7 shim, which is
// stretched to the back buffer keeping the movie's aspect (pillarbox on 16:9). Frames are paced by the clock, the
// sound goes to the MSS mixer through binkff_mix. Texture videos are not used by AvP2 and stay unsupported.
#include "bdefs.h"
#include "binkvideomgrimpl.h"
#include "render.h"
#include "dsys_interface.h"
#include <ddraw.h>
#include "bink_ff.h"
#include <stdio.h>

namespace
{
// The BINK the engine sees (Width/Height/Frames/FrameNum) plus our decoder.
struct XBink : BINK
{
	BinkFF *ff;
	double fps;
	uint32 start;	// timeGetTime() of frame 0
	bool eof;
	bool decoded;	// FrameNum's picture is in the surface
};

void to_posix(const char *in, char *out, size_t size)
{
	size_t i = 0;
	for (; in && in[i] && i + 1 < size; i++)
		out[i] = (in[i] == '\\') ? '/' : in[i];
	out[i] = 0;
}

XBink *X(BINK *b) { return (XBink *)b; }
}

// ------------------------------------------------------------------------------ BinkVideoMgr

BinkVideoMgr::BinkVideoMgr(CClientMgr *pClientMgr) : VideoMgr(pClientMgr)
{
	m_hBinkDLL = LTNULL;
}

BinkVideoMgr::~BinkVideoMgr() {}

LTRESULT BinkVideoMgr::Init() { return LT_OK; }

LTRESULT BinkVideoMgr::CreateVideo(const char *pFilename, uint32 flags, VideoInst *&pVideo, LTBOOL bTexture)
{
	pVideo = LTNULL;
	BinkVideoInst *pInst = new BinkVideoInst(this);
	LTRESULT r = pInst->Init(pFilename, flags, bTexture);
	if (r == LT_OK)
		r = bTexture ? pInst->InitTexture() : pInst->InitScreen();
	if (r != LT_OK)
	{
		pInst->Release();
		return r;
	}
	m_Videos.AddTail(pInst, &pInst->m_Link);
	pVideo = pInst;
	return LT_OK;
}

LTRESULT BinkVideoMgr::CreateScreenVideo(const char *pFilename, uint32 flags, VideoInst *&pVideo)
{
	return CreateVideo(pFilename, flags, pVideo, LTFALSE);
}

LTRESULT BinkVideoMgr::CreateTextureVideo(const char *pFilename, uint32 flags, VideoInst *&pVideo)
{
	return CreateVideo(pFilename, flags, pVideo, LTTRUE);
}

// ------------------------------------------------------------------------------ BinkVideoInst

BinkVideoInst::BinkVideoInst(BinkVideoMgr *pMgr)
{
	m_bnk = LTNULL;
	m_pMgr = pMgr;
	m_pSurface = LTNULL;
	m_pTextureData = LTNULL;
	m_BufferFormat = 0;
	m_Flags = 0;
	m_bTexture = LTFALSE;
}

BinkVideoInst::~BinkVideoInst() { Term(); }

void BinkVideoInst::Term()
{
	if (m_bnk)
	{
		binkff_close(X(m_bnk)->ff);
		delete X(m_bnk);
		m_bnk = LTNULL;
	}
	OnRenderTerm();
}

LTRESULT BinkVideoInst::Init(const char *pFilename, uint32 flags, LTBOOL bTexture)
{
	if (bTexture)
		RETURN_ERROR_PARAM(1, BinkVideoInst::Init, LT_UNSUPPORTED, "texture videos");
	char path[MAX_PATH];
	to_posix(pFilename, path, sizeof path);
	BinkFF *ff = binkff_open(path, 1);
	fprintf(stderr, "avp2: bink abrir '%s' -> %s\n", path, ff ? "ok" : "falhou");
	if (!ff)
		RETURN_ERROR_PARAM(1, BinkVideoInst::Init, LT_MISSINGFILE, "BinkOpen failed");
	XBink *b = new XBink;
	memset(b, 0, sizeof *b);
	b->ff = ff;
	uint32_t w, h, frames;
	binkff_info(ff, &w, &h, &frames, &b->fps);
	b->Width = w;
	b->Height = h;
	b->Frames = frames;
	b->FrameNum = 0;
	b->start = timeGetTime();
	m_bnk = b;
	m_bTexture = bTexture;
	m_Flags = flags;
	dsi_ConsolePrint("Bink: %s %ux%u, %u frames, %.2f fps", pFilename, w, h, frames, b->fps);
	fprintf(stderr, "avp2: bink %ux%u, %u quadros, %.2f fps\n", (unsigned)w, (unsigned)h, (unsigned)frames, b->fps);
	return LT_OK;
}

LTRESULT BinkVideoInst::InitScreen()
{
	OnRenderTerm();
	LPDIRECTDRAW7 pDD;
	if (!m_bnk || !g_Render.m_bInitted || !(pDD = (LPDIRECTDRAW7)g_Render.GetHook((char *)"LPDIRECTDRAW")))
		RETURN_ERROR(1, BinkVideoInst::InitScreen, LT_NOTINITIALIZED);

	DDSURFACEDESC2 ddsd;
	memset(&ddsd, 0, sizeof ddsd);
	ddsd.dwSize = sizeof ddsd;
	ddsd.dwFlags = DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT;
	ddsd.dwWidth = m_bnk->Width;
	ddsd.dwHeight = m_bnk->Height;
	ddsd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
	ddsd.ddpfPixelFormat.dwSize = sizeof ddsd.ddpfPixelFormat;
	ddsd.ddpfPixelFormat.dwFlags = DDPF_RGB;
	ddsd.ddpfPixelFormat.dwRGBBitCount = 32;
	ddsd.ddpfPixelFormat.dwRBitMask = 0xff0000;
	ddsd.ddpfPixelFormat.dwGBitMask = 0xff00;
	ddsd.ddpfPixelFormat.dwBBitMask = 0xff;
	if (pDD->CreateSurface(&ddsd, &m_pSurface, LTNULL) != DD_OK)
	{
		m_pSurface = LTNULL;
		RETURN_ERROR_PARAM(1, BinkVideoInst::InitScreen, LT_ERROR, "IDirectDraw::CreateSurface failed");
	}
	DDBLTFX fx;
	memset(&fx, 0, sizeof fx);
	fx.dwSize = sizeof fx;
	m_pSurface->Blt(LTNULL, LTNULL, LTNULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
	return LT_OK;
}

LTRESULT BinkVideoInst::InitTexture() { RETURN_ERROR(1, BinkVideoInst::InitTexture, LT_UNSUPPORTED); }

void BinkVideoInst::OnRenderInit()
{
	if (!m_bTexture && InitScreen() != LT_OK)
		Term();
}

void BinkVideoInst::OnRenderTerm()
{
	if (m_pSurface)
	{
		m_pSurface->Release();
		m_pSurface = LTNULL;
	}
}

LTRESULT BinkVideoInst::Update() { return LT_FINISHED; }

LTRESULT BinkVideoInst::DrawVideo()
{
	if (m_bnk && m_pSurface)
		return UpdateOnScreen();
	return LT_FINISHED;
}

LTRESULT BinkVideoInst::GetVideoStatus()
{
	if (m_bnk)
		return IsAtLastFrame() ? LT_FINISHED : LT_OK;
	return LT_FINISHED;
}

void BinkVideoInst::Release()
{
	if (m_pMgr->m_Videos.FindElement(this) != BAD_INDEX)
		m_pMgr->m_Videos.RemoveAt(&m_Link);
	delete this;
}

LTRESULT BinkVideoInst::BindToSurface(Surface *) { RETURN_ERROR(1, BinkVideoInst::BindToSurface, LT_UNSUPPORTED); }
void BinkVideoInst::OnSurfaceDestroyed(Surface *) {}
void BinkVideoInst::OnTextureDestroyed(SharedTexture *) {}

LTBOOL BinkVideoInst::IsAtLastFrame()
{
	if (!m_bnk)
		return LTTRUE;
	XBink *b = X(m_bnk);
	return b->eof || (b->decoded && m_bnk->FrameNum + 1 >= m_bnk->Frames);
}

LTRESULT BinkVideoInst::UpdateOnScreen()
{
	LPDIRECTDRAWSURFACE7 pBack = (LPDIRECTDRAWSURFACE7)g_Render.GetHook((char *)"BACKBUFFER");
	if (!pBack)
		fprintf(stderr, "avp2: bink sem back buffer\n");
	if (!pBack)
		RETURN_ERROR_PARAM(2, BinkVideoInst::UpdateOnScreen, LT_NOTINITIALIZED, "GetHook(BACKBUFFER) failed");

	// Decode every frame that is due (skipping pictures when the game runs slower than the movie).
	XBink *b = X(m_bnk);
	// Ate o primeiro quadro ficar pronto o relogio (e o som) espera.
	uint32 due = b->decoded ? (uint32)((timeGetTime() - b->start) / 1000.0 * b->fps) : 0;
	if (due >= m_bnk->Frames)
		due = m_bnk->Frames - 1;
	uint32_t num = 0;
	const uint32_t *pic = binkff_show(b->ff, due, &num);
	if (pic)
	{
		DDSURFACEDESC2 ddsd;
		memset(&ddsd, 0, sizeof ddsd);
		ddsd.dwSize = sizeof ddsd;
		if (m_pSurface->Lock(LTNULL, &ddsd, DDLOCK_WAIT | DDLOCK_WRITEONLY, LTNULL) == DD_OK)
		{
			for (uint32 y = 0; y < m_bnk->Height; y++)
				memcpy((char *)ddsd.lpSurface + y * ddsd.lPitch, pic + y * m_bnk->Width, m_bnk->Width * 4);
			m_pSurface->Unlock(LTNULL);
		}
		binkff_release(b->ff);
		m_bnk->FrameNum = num;
		if (!b->decoded)
		{
			b->decoded = true;
			b->start = timeGetTime();
			binkff_play_audio(b->ff);
		}
	}
	else if (binkff_finished(b->ff) && !b->eof)
	{
		fprintf(stderr, "avp2: bink fim no quadro %u de %u (%u ms, %u pulados)\n", (unsigned)m_bnk->FrameNum,
			(unsigned)m_bnk->Frames, (unsigned)(timeGetTime() - b->start), (unsigned)binkff_skipped(b->ff));
		b->eof = true;
	}

	// avp360: tela cheia 16:9 sem barras e sem distorcer: o filme cobre a tela toda mantendo a proporcao e o que sobra
	// (em cima e embaixo, num filme 4:3) e cortado da origem.
	const LONG sw = g_Render.m_Width, sh = g_Render.m_Height;
	const double vw = m_bnk->Width, vh = m_bnk->Height;
	RECT src = { 0, 0, (LONG)m_bnk->Width, (LONG)m_bnk->Height };
	RECT dst = { 0, 0, sw, sh };
	if ((double)sw / sh > vw / vh)
	{
		LONG ch = (LONG)(vw * sh / sw + 0.5);	// altura de origem que cabe na proporcao da tela
		src.top = (LONG)((vh - ch) / 2);
		src.bottom = src.top + ch;
	}
	else
	{
		LONG cw = (LONG)(vh * sw / sh + 0.5);
		src.left = (LONG)((vw - cw) / 2);
		src.right = src.left + cw;
	}
	pBack->Blt(&dst, m_pSurface, &src, DDBLT_WAIT, LTNULL);
	return LT_OK;
}

LTRESULT BinkVideoInst::UpdateTextureVideo() { return LT_FINISHED; }
