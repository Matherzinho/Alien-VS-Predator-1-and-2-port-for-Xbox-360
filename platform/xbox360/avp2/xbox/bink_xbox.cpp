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
		RETURN_ERROR_PARAM(2, BinkVideoInst::UpdateOnScreen, LT_NOTINITIALIZED, "GetHook(BACKBUFFER) failed");

	// Decode every frame that is due (skipping pictures when the game runs slower than the movie).
	XBink *b = X(m_bnk);
	const double elapsed = (timeGetTime() - b->start) / 1000.0;
	uint32 due = (uint32)(elapsed * b->fps);
	if (due >= m_bnk->Frames)
		due = m_bnk->Frames - 1;
	while (!b->eof && (!b->decoded || m_bnk->FrameNum < due))
	{
		DDSURFACEDESC2 ddsd;
		memset(&ddsd, 0, sizeof ddsd);
		ddsd.dwSize = sizeof ddsd;
		if (m_pSurface->Lock(LTNULL, &ddsd, DDLOCK_WAIT | DDLOCK_WRITEONLY, LTNULL) != DD_OK)
			break;
		int ok = binkff_next_frame(b->ff, (uint32_t *)ddsd.lpSurface, ddsd.lPitch);
		m_pSurface->Unlock(LTNULL);
		if (!ok)
		{
			b->eof = true;
			break;
		}
		if (b->decoded)
			m_bnk->FrameNum++;
		b->decoded = true;
	}

	RECT src = { 0, 0, (LONG)m_bnk->Width, (LONG)m_bnk->Height };
	const LONG sw = g_Render.m_Width, sh = g_Render.m_Height;
	RECT dst;
	if (m_Flags & PLAYBACK_FULLSCREEN)
	{
		// The whole screen height, keeping the movie's proportions.
		LONG w = (LONG)((double)sh * m_bnk->Width / m_bnk->Height);
		if (w > sw)
			w = sw;
		LONG h = (LONG)((double)w * m_bnk->Height / m_bnk->Width);
		dst.left = (sw - w) / 2;
		dst.top = (sh - h) / 2;
		dst.right = dst.left + w;
		dst.bottom = dst.top + h;
	}
	else
	{
		dst.left = (sw - (LONG)m_bnk->Width) / 2;
		dst.top = (sh - (LONG)m_bnk->Height) / 2;
		dst.right = dst.left + m_bnk->Width;
		dst.bottom = dst.top + m_bnk->Height;
	}
	pBack->Blt(&dst, m_pSurface, &src, DDBLT_WAIT, LTNULL);
	return LT_OK;
}

LTRESULT BinkVideoInst::UpdateTextureVideo() { return LT_FINISHED; }
