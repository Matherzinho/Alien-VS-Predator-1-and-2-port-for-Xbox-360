/* avp360: traduz os estagios de textura do Direct3D 7 para as constantes dos shaders curtos (tl1/tl2.frag), quando o
 * resultado e exatamente o de tl.frag. O shader completo gasta dezenas de instrucoes por pixel; estes, meia duzia.
 * Por canal:  cur = sat((kd*difusa + 1-kd) * (k0*t0 + j0));  cur = sat(cur*(m*t1 + n) + p*t1 + q)
 * c[0]=kd c[1]=k0 c[2]=j0 c[3]=(nevoa, ref) c[4]=teste de alfa c[5]=especular c[6]=m c[7]=n c[8]=p c[9]=q */
#ifndef AVP360_FAST_STAGE_H
#define AVP360_FAST_STAGE_H
#include <string.h>

enum { FS_KD, FS_K0, FS_J0, FS_FOG, FS_TEST, FS_SPEC, FS_M, FS_N, FS_P, FS_Q, FS_COUNT };

struct FsOp { DWORD op, a1, a2; };

/* Um canal (0..3). cur/tex/tf: o que o argumento e; false se a combinacao nao cabe na forma curta. */
static bool fs_stage0(const FsOp &o, const float tf[4], int ch, float c[FS_COUNT][4])
{
	int d = 0, t = 0;
	float k = 1.0f;
	const DWORD args[2] = { o.a1, o.a2 };
	bool use[2] = { true, true };
	switch (o.op)
	{
	case D3DTOP_SELECTARG1: use[1] = false; break;
	case D3DTOP_SELECTARG2: use[0] = false; break;
	case D3DTOP_MODULATE: break;
	case D3DTOP_MODULATE2X: k = 2.0f; break;
	case D3DTOP_MODULATE4X: k = 4.0f; break;
	default: return false;
	}
	for (int i = 0; i < 2; i++)
	{
		if (!use[i])
			continue;
		switch (args[i])	/* com COMPLEMENT ou ALPHAREPLICATE nenhum caso bate */
		{
		case D3DTA_DIFFUSE: case D3DTA_CURRENT: d++; break;
		case D3DTA_TEXTURE: t++; break;
		case D3DTA_TFACTOR: k *= tf[ch]; break;
		default: return false;
		}
	}
	if (d > 1 || t > 1)
		return false;
	c[FS_KD][ch] = (float)d;
	c[FS_K0][ch] = t ? k : 0.0f;
	c[FS_J0][ch] = t ? 0.0f : k;
	return true;
}

static bool fs_stage1(const FsOp &o, const float tf[4], int ch, float c[FS_COUNT][4])
{
	enum { K_CUR, K_TEX, K_CONST, K_DIF };
	int kind[2];
	float v[2] = { 1.0f, 1.0f };
	const DWORD args[2] = { o.a1, o.a2 };
	float m = 0.0f, n = 0.0f, p = 0.0f, q = 0.0f, scale = 1.0f;
	const bool first = o.op != D3DTOP_SELECTARG2, second = o.op != D3DTOP_SELECTARG1;
	for (int i = 0; i < 2; i++)
	{
		kind[i] = K_CONST;
		if (!(i ? second : first))
			continue;
		switch (args[i])
		{
		case D3DTA_CURRENT: kind[i] = K_CUR; break;
		case D3DTA_TEXTURE: kind[i] = K_TEX; break;
		case D3DTA_TFACTOR: v[i] = tf[ch]; break;
		case D3DTA_DIFFUSE: kind[i] = K_DIF; break;
		default: return false;
		}
	}
	float sign = 1.0f;
	switch (o.op)
	{
	case D3DTOP_MODULATE4X: scale = 4.0f; goto mul;
	case D3DTOP_MODULATE2X: scale = 2.0f; goto mul;
	case D3DTOP_MODULATE:
	mul:
		if (kind[0] == K_DIF || kind[1] == K_DIF)
		{
			/* difusa entra no primeiro produto, se ele ainda nao a tem e nao satura no meio */
			const int other = kind[0] == K_DIF ? kind[1] : kind[0];
			if (other != K_CUR || c[FS_KD][ch] != 0.0f || c[FS_K0][ch] + c[FS_J0][ch] > 1.0f)
				return false;
			c[FS_KD][ch] = 1.0f;
			n = scale;
		}
		else if (kind[0] == K_CONST && kind[1] == K_CONST) q = scale * v[0] * v[1];
		else if (kind[0] == kind[1]) return false;
		else if (kind[0] != K_CONST && kind[1] != K_CONST) m = scale;
		else if (kind[0] == K_CUR || kind[1] == K_CUR) n = scale * v[0] * v[1];
		else p = scale * v[0] * v[1];
		break;
	case D3DTOP_SELECTARG1: case D3DTOP_SELECTARG2: case D3DTOP_ADD: case D3DTOP_SUBTRACT:
	case D3DTOP_ADDSIGNED: case D3DTOP_ADDSIGNED2X:
		if (o.op == D3DTOP_SUBTRACT) sign = -1.0f;
		if (o.op == D3DTOP_ADDSIGNED2X) scale = 2.0f;
		for (int i = 0; i < 2; i++)
		{
			if (!(i ? second : first))
				continue;
			const float s = scale * (i ? sign : 1.0f);
			if (kind[i] == K_CUR) n += s;
			else if (kind[i] == K_TEX) p += s;
			else if (kind[i] == K_CONST) q += s * v[i];
			else return false;
		}
		if (o.op == D3DTOP_ADDSIGNED || o.op == D3DTOP_ADDSIGNED2X) q -= 0.5f * scale;
		break;
	default:
		return false;
	}
	c[FS_M][ch] = m; c[FS_N][ch] = n; c[FS_P][ch] = p; c[FS_Q][ch] = q;
	return true;
}

/* 0: precisa de tl.frag; 1 ou 2: texturas do shader curto. Preenche c, menos FS_FOG, FS_TEST e FS_SPEC. */
static int fs_build(bool on0, bool on1, const FsOp color[2], const FsOp alpha[2], const float tf[4],
	float c[FS_COUNT][4])
{
	for (int ch = 0; ch < 4; ch++)
	{
		const FsOp *o = ch < 3 ? color : alpha;
		if (!on0)
		{
			c[FS_KD][ch] = c[FS_J0][ch] = 1.0f;
			c[FS_K0][ch] = 0.0f;
		}
		else if (!fs_stage0(o[0], tf, ch, c))
			return 0;
		if (on1 && !fs_stage1(o[1], tf, ch, c))
			return 0;
	}
	return on1 ? 2 : 1;
}
#endif