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
#include <pthread.h>
#include "bink_ff.h"
#include "xaudio.h"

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

#define SLOTS 4	/* quadros prontos esperando a vez */

struct BinkFF
{
	/* fila de quadros prontos: so a thread do filme avanca wr, so a do jogo avanca rd */
	uint32_t *slot[SLOTS];
	uint32_t slot_num[SLOTS];
	volatile uint32_t wr, rd, due;
	volatile int quit, done;
	pthread_t thread;
	int started;
	uint32_t skipped;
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
static volatile int g_Active, g_Mixing;

static void ring_reset(void)
{
	g_Active = 0;
	__sync_synchronize();
	while (g_Mixing)	/* o mixer roda em outro nucleo: espera ele largar o anel */
		xthread_sleep(1);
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
	g_Mixing = 1;
	__sync_synchronize();
	if (!g_Active)
	{
		g_Mixing = 0;
		return;
	}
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
	__sync_synchronize();
	g_Mixing = 0;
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

static void *movie_thread(void *arg);
static void convert_init(int full);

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
		const int bufsize = 256 * 1024;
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
		b->frames = vs->nb_frames > 0 ? (uint32_t)vs->nb_frames : (vs->duration > 0 ? (uint32_t)vs->duration : 0);
		if (b->frames == 0)
		{
			/* avp360: o demuxer nao preencheu: a contagem fica no cabecalho do .bik (offset 8, little-endian). Com 1 o
			 * jogo achava que o filme ja estava no ultimo quadro e pulava todos. */
			unsigned char h[12];
			long cur = ftell(b->fp);
			fseek(b->fp, 0, SEEK_SET);
			if (fread(h, 1, 12, b->fp) == 12)
				b->frames = h[8] | (h[9] << 8) | (h[10] << 16) | ((uint32_t)h[11] << 24);
			fseek(b->fp, cur, SEEK_SET);
			if (b->frames == 0)
				b->frames = 0x7fffffff;	/* desconhecido: termina pelo fim do arquivo */
		}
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
	for (int i = 0; i < SLOTS; i++)
		if (!(b->slot[i] = (uint32_t *)malloc((size_t)b->width * b->height * 4)))
			goto fail;
	/* Decodifica em outro nucleo; o jogo so copia o quadro pronto. */
	if (pthread_create(&b->thread, NULL, movie_thread, b) != 0)
		goto fail;
	b->started = 1;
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

/* Tabelas da conversao: sem multiplicacao nem desvio por pixel (o Xenon executa em ordem e paga caro por desvios). */
static uint8_t g_Clamp[2048];
static int g_Yt[256], g_Rv[256], g_Gu[256], g_Gv[256], g_Bu[256], g_TabFull = -1;

static void convert_init(int full)
{
	if (g_TabFull == full)
		return;
	const int ys = full ? 256 : 298, yo = full ? 0 : 16;
	const int rv = full ? 359 : 409, gu = full ? 88 : 100, gv = full ? 183 : 208, bu = full ? 454 : 516;
	for (int i = 0; i < 2048; i++)
		g_Clamp[i] = (uint8_t)(i < 768 ? 0 : i > 768 + 255 ? 255 : i - 768);
	for (int i = 0; i < 256; i++)
	{
		g_Yt[i] = (i - yo) * ys + 128 + (768 << 8);	/* o deslocamento deixa o indice sempre positivo */
		g_Rv[i] = rv * (i - 128);
		g_Gu[i] = -gu * (i - 128);
		g_Gv[i] = -gv * (i - 128);
		g_Bu[i] = bu * (i - 128);
	}
	g_TabFull = full;
}

/* YUV 4:2:0 -> X8R8G8B8 (BT.601, limited or full range as the decoder reports). */
static void convert(const AVFrame *f, uint32_t *dst, int pitch, uint32_t w, uint32_t h)
{
	convert_init(f->color_range == AVCOL_RANGE_JPEG);
	for (uint32_t y = 0; y < h; y++)
	{
		const uint8_t *Y = f->data[0] + y * f->linesize[0];
		const uint8_t *U = f->data[1] + (y >> 1) * f->linesize[1];
		const uint8_t *V = f->data[2] + (y >> 1) * f->linesize[2];
		uint32_t *out = (uint32_t *)((uint8_t *)dst + y * pitch);
		for (uint32_t x = 0; x < w; x += 2)
		{
			const unsigned u = *U++, v = *V++;
			const int r = g_Rv[v], g = g_Gu[u] + g_Gv[v], bl = g_Bu[u];
			int c = g_Yt[Y[x]];
			out[x] = 0xff000000u | (uint32_t)g_Clamp[(c + r) >> 8] << 16 | (uint32_t)g_Clamp[(c + g) >> 8] << 8 |
				g_Clamp[(c + bl) >> 8];
			if (x + 1 < w)
			{
				c = g_Yt[Y[x + 1]];
				out[x + 1] = 0xff000000u | (uint32_t)g_Clamp[(c + r) >> 8] << 16 | (uint32_t)g_Clamp[(c + g) >> 8] << 8 |
					g_Clamp[(c + bl) >> 8];
			}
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

/* Decodifica o proximo quadro; dst NULL: so decodifica (quadro atrasado que nao vai aparecer). */
static int next_frame(BinkFF *b, uint32_t *dst, int pitch)
{
	if (!b || b->eof)
		return 0;
	for (;;)
	{
		int r = avcodec_receive_frame(b->vdec, b->frame);
		if (r == 0)
		{
			if (dst && (b->frame->format == AV_PIX_FMT_YUV420P || b->frame->format == AV_PIX_FMT_YUVA420P))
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

static void *movie_thread(void *arg)
{
	BinkFF *b = (BinkFF *)arg;
	uint32_t n = 0, skipped = 0;
	xthread_move(4);
	while (!b->quit)
	{
		if (b->wr - b->rd >= SLOTS)
		{
			xthread_sleep(2);
			continue;
		}
		const int late = n < b->due && skipped < 4;
		const uint32_t s = b->wr % SLOTS;
		if (!next_frame(b, late ? NULL : b->slot[s], (int)b->width * 4))
			break;
		if (late)
		{
			skipped++;
			b->skipped++;
		}
		else
		{
			skipped = 0;
			b->slot_num[s] = n;
			__sync_synchronize();
			b->wr++;
		}
		n++;
	}
	__sync_synchronize();
	b->done = 1;
	return NULL;
}

const uint32_t *binkff_show(BinkFF *b, uint32_t due, uint32_t *num)
{
	b->due = due;
	const uint32_t wr = b->wr;
	__sync_synchronize();
	while (wr - b->rd >= 2 && b->slot_num[(b->rd + 1) % SLOTS] <= due)
		b->rd++;
	if (wr == b->rd || b->slot_num[b->rd % SLOTS] > due)
		return NULL;
	*num = b->slot_num[b->rd % SLOTS];
	return b->slot[b->rd % SLOTS];
}

void binkff_release(BinkFF *b)
{
	__sync_synchronize();
	b->rd++;
}

void binkff_play_audio(BinkFF *b)
{
	__sync_synchronize();
	g_Active = b->astream >= 0;
}

int binkff_finished(const BinkFF *b) { return b->done && b->rd == b->wr; }
uint32_t binkff_skipped(const BinkFF *b) { return b->skipped; }

void binkff_close(BinkFF *b)
{
	if (!b)
		return;
	if (b->started)
	{
		b->quit = 1;
		pthread_join(b->thread, NULL);
	}
	for (int i = 0; i < SLOTS; i++)
		free(b->slot[i]);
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
