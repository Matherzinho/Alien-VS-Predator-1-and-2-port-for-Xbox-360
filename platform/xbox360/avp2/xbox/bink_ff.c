/* avp360: see bink_ff.h. The movie file goes through our own AVIOContext (FFmpeg is built without protocols), video
 * frames are converted from YUV 4:2:0 to X8R8G8B8 here (no libswscale) and the sound is resampled to the 48 kHz mixer
 * through a single-producer/single-consumer ring read by binkff_mix. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavcodec/avcodec.h>
#include <libavutil/mem.h>
#include "bink_ff.h"

/* libavutil's random_seed.c mixes clock() into its entropy; newlib's clock() calls times(), which the xsdk libc does
 * not provide. No process times here: report none. */
#include <sys/times.h>
clock_t times(struct tms *t)
{
	if (t)
		memset(t, 0, sizeof *t);
	return 0;
}

#define MIX_RATE 48000
#define RING_FRAMES (MIX_RATE * 4)	/* 4 s of stereo */

struct BinkFF
{
	FILE *fp;
	AVIOContext *io;
	AVFormatContext *fmt;
	AVCodecContext *vdec, *adec;
	int vstream, astream;
	AVPacket *pkt;
	AVFrame *frame;
	uint32_t width, height, frames;
	double fps;
	int eof;
	/* resampler state (input rate -> 48 kHz) */
	double step, phase;
	float last_l, last_r;
};

/* ---------------------------------------------------------------- audio ring */

static float g_RingL[RING_FRAMES], g_RingR[RING_FRAMES];
static volatile uint32_t g_Read, g_Write;	/* g_Write: producer (game thread), g_Read: consumer (audio thread) */
static volatile int g_Active;

static void ring_reset(void)
{
	g_Active = 0;
	__sync_synchronize();
	g_Read = g_Write = 0;
}

static void ring_push(float l, float r)
{
	uint32_t w = g_Write, next = (w + 1) % RING_FRAMES;
	if (next == g_Read)
		return;	/* full: drop (video ran far ahead of the sound) */
	g_RingL[w] = l;
	g_RingR[w] = r;
	__sync_synchronize();
	g_Write = next;
}

void binkff_mix(float *left, float *right, int frames)
{
	if (!g_Active)
		return;
	uint32_t r = g_Read;
	for (int i = 0; i < frames; i++)
	{
		if (r == g_Write)
			break;
		left[i] += g_RingL[r];
		right[i] += g_RingR[r];
		r = (r + 1) % RING_FRAMES;
	}
	__sync_synchronize();
	g_Read = r;
}

/* Linear resampling of one decoded audio frame (any sample format FFmpeg's binkaudio gives: planar or packed float). */
static void push_audio(BinkFF *b, const AVFrame *f)
{
	const int ch = f->ch_layout.nb_channels;
	const int planar = av_sample_fmt_is_planar((enum AVSampleFormat)f->format);
	if (f->format != AV_SAMPLE_FMT_FLTP && f->format != AV_SAMPLE_FMT_FLT)
		return;
	for (int i = 0; i < f->nb_samples; i++)
	{
		float l, r;
		if (planar)
		{
			l = ((const float *)f->extended_data[0])[i];
			r = ch > 1 ? ((const float *)f->extended_data[1])[i] : l;
		}
		else
		{
			l = ((const float *)f->extended_data[0])[i * ch];
			r = ch > 1 ? ((const float *)f->extended_data[0])[i * ch + 1] : l;
		}
		/* output samples that fall between the previous input sample and this one */
		while (b->phase < 1.0)
		{
			float t = (float)b->phase;
			ring_push(b->last_l + (l - b->last_l) * t, b->last_r + (r - b->last_r) * t);
			b->phase += b->step;
		}
		b->phase -= 1.0;
		b->last_l = l;
		b->last_r = r;
	}
}

/* ---------------------------------------------------------------- file I/O */

static int io_read(void *opaque, uint8_t *buf, int size)
{
	size_t n = fread(buf, 1, (size_t)size, (FILE *)opaque);
	return n ? (int)n : AVERROR_EOF;
}

static int64_t io_seek(void *opaque, int64_t offset, int whence)
{
	FILE *fp = (FILE *)opaque;
	if (whence == AVSEEK_SIZE)
	{
		long cur = ftell(fp);
		fseek(fp, 0, SEEK_END);
		long size = ftell(fp);
		fseek(fp, cur, SEEK_SET);
		return size;
	}
	if (fseek(fp, (long)offset, whence & ~AVSEEK_FORCE) != 0)
		return -1;
	return ftell(fp);
}

static AVCodecContext *open_decoder(AVStream *st)
{
	const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
	if (!codec)
		return NULL;
	AVCodecContext *c = avcodec_alloc_context3(codec);
	if (!c)
		return NULL;
	if (avcodec_parameters_to_context(c, st->codecpar) < 0 || avcodec_open2(c, codec, NULL) < 0)
	{
		avcodec_free_context(&c);
		return NULL;
	}
	return c;
}

BinkFF *binkff_open(const char *path, int with_audio)
{
	BinkFF *b = (BinkFF *)calloc(1, sizeof *b);
	if (!b)
		return NULL;
	b->vstream = b->astream = -1;
	b->fp = fopen(path, "rb");
	if (!b->fp)
		goto fail;
	{
		const int bufsize = 64 * 1024;
		uint8_t *buf = (uint8_t *)av_malloc(bufsize);
		if (!buf)
			goto fail;
		b->io = avio_alloc_context(buf, bufsize, 0, b->fp, io_read, NULL, io_seek);
		if (!b->io)
		{
			av_free(buf);
			goto fail;
		}
	}
	b->fmt = avformat_alloc_context();
	if (!b->fmt)
		goto fail;
	b->fmt->pb = b->io;
	if (avformat_open_input(&b->fmt, NULL, av_find_input_format("bink"), NULL) < 0)
	{
		b->fmt = NULL;	/* freed by avformat_open_input on failure */
		goto fail;
	}
	if (avformat_find_stream_info(b->fmt, NULL) < 0)
		goto fail;
	for (unsigned i = 0; i < b->fmt->nb_streams; i++)
	{
		AVStream *st = b->fmt->streams[i];
		if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && b->vstream < 0)
			b->vstream = (int)i;
		else if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && b->astream < 0 && with_audio)
			b->astream = (int)i;
		else
			st->discard = AVDISCARD_ALL;
	}
	if (b->vstream < 0)
		goto fail;
	{
		AVStream *vs = b->fmt->streams[b->vstream];
		b->vdec = open_decoder(vs);
		if (!b->vdec)
			goto fail;
		b->width = (uint32_t)vs->codecpar->width;
		b->height = (uint32_t)vs->codecpar->height;
		b->frames = vs->nb_frames > 0 ? (uint32_t)vs->nb_frames : 1;
		AVRational r = vs->avg_frame_rate.num ? vs->avg_frame_rate : vs->r_frame_rate;
		b->fps = (r.num && r.den) ? (double)r.num / r.den : 15.0;
	}
	if (b->astream >= 0)
	{
		b->adec = open_decoder(b->fmt->streams[b->astream]);
		if (b->adec && b->adec->sample_rate > 0)
			b->step = (double)b->adec->sample_rate / MIX_RATE;
		else
			b->astream = -1;
	}
	b->pkt = av_packet_alloc();
	b->frame = av_frame_alloc();
	if (!b->pkt || !b->frame)
		goto fail;
	ring_reset();
	g_Active = b->astream >= 0;
	return b;
fail:
	binkff_close(b);
	return NULL;
}

void binkff_info(const BinkFF *b, uint32_t *width, uint32_t *height, uint32_t *frames, double *fps)
{
	*width = b->width;
	*height = b->height;
	*frames = b->frames;
	*fps = b->fps;
}

static inline uint32_t clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint32_t)v; }

/* YUV 4:2:0 -> X8R8G8B8 (BT.601, limited or full range as the decoder reports). */
static void convert(const AVFrame *f, uint32_t *dst, int pitch, uint32_t w, uint32_t h)
{
	const int full = f->color_range == AVCOL_RANGE_JPEG;
	const int ys = full ? 256 : 298, yo = full ? 0 : 16;
	const int rv = full ? 359 : 409, gu = full ? 88 : 100, gv = full ? 183 : 208, bu = full ? 454 : 516;
	for (uint32_t y = 0; y < h; y++)
	{
		const uint8_t *Y = f->data[0] + y * f->linesize[0];
		const uint8_t *U = f->data[1] + (y >> 1) * f->linesize[1];
		const uint8_t *V = f->data[2] + (y >> 1) * f->linesize[2];
		uint32_t *out = (uint32_t *)((uint8_t *)dst + y * pitch);
		for (uint32_t x = 0; x < w; x++)
		{
			int c = (Y[x] - yo) * ys, d = U[x >> 1] - 128, e = V[x >> 1] - 128;
			out[x] = 0xff000000u | clamp8((c + rv * e + 128) >> 8) << 16 | clamp8((c - gu * d - gv * e + 128) >> 8) << 8 |
				clamp8((c + bu * d + 128) >> 8);
		}
	}
}

static void drain_audio(BinkFF *b)
{
	while (avcodec_receive_frame(b->adec, b->frame) == 0)
	{
		push_audio(b, b->frame);
		av_frame_unref(b->frame);
	}
}

int binkff_next_frame(BinkFF *b, uint32_t *dst, int pitch)
{
	if (!b || b->eof)
		return 0;
	for (;;)
	{
		int r = avcodec_receive_frame(b->vdec, b->frame);
		if (r == 0)
		{
			if (b->frame->format == AV_PIX_FMT_YUV420P || b->frame->format == AV_PIX_FMT_YUVA420P)
				convert(b->frame, dst, pitch, b->width, b->height);
			av_frame_unref(b->frame);
			return 1;
		}
		if (r == AVERROR_EOF)
		{
			b->eof = 1;
			return 0;
		}
		if (av_read_frame(b->fmt, b->pkt) < 0)
		{
			avcodec_send_packet(b->vdec, NULL);	/* flush the last frames */
			continue;
		}
		if (b->pkt->stream_index == b->vstream)
			avcodec_send_packet(b->vdec, b->pkt);
		else if (b->pkt->stream_index == b->astream && b->adec)
		{
			if (avcodec_send_packet(b->adec, b->pkt) == 0)
				drain_audio(b);
		}
		av_packet_unref(b->pkt);
	}
}

void binkff_close(BinkFF *b)
{
	if (!b)
		return;
	ring_reset();
	av_frame_free(&b->frame);
	av_packet_free(&b->pkt);
	avcodec_free_context(&b->vdec);
	avcodec_free_context(&b->adec);
	if (b->fmt)
		avformat_close_input(&b->fmt);
	if (b->io)
	{
		av_freep(&b->io->buffer);
		avio_context_free(&b->io);
	}
	if (b->fp)
		fclose(b->fp);
	free(b);
}
