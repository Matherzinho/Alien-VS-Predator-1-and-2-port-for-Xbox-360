#ifndef AVP360_TL_CONVERT_H
#define AVP360_TL_CONVERT_H
#include <string.h>
#include "xdev.h"

// The common pretransformed formats have a fixed layout. Keep layout decisions outside the vertex loop.
template<unsigned Textures, bool Specular, bool FirstUV>
static inline void xdev_convert_tl(const void *data, uint32_t count, XDevVertex *out)
{
	const uint32_t *src = (const uint32_t *)data;
	const unsigned stride = 5 + (Specular ? 1 : 0) + Textures * 2;
	const unsigned uv = 5 + (Specular ? 1 : 0);
	for (uint32_t i = 0; i < count; i++, src += stride)
	{
		XDevVertex *v = out + i;
		memcpy(v, src, 16);
		const uint32_t d = src[4];
		v->diffuse = (d & 0xff00ff00u) | ((d >> 16) & 0xffu) | ((d & 0xffu) << 16);
		if (Specular)
		{
			const uint32_t s = src[5];
			v->specular = (s & 0xff00ff00u) | ((s >> 16) & 0xffu) | ((s & 0xffu) << 16);
		}
		else
			v->specular = 0xff000000u;
		memcpy(&v->u0, src + uv, 8);
		memcpy(&v->u1, src + uv + (Textures == 2 && !FirstUV ? 2 : 0), 8);
	}
}

template<unsigned Textures, bool Specular>
static inline void xdev_convert_tl_uv(const void *data, uint32_t count, XDevVertex *out, bool firstUV)
{
	if (firstUV)
		xdev_convert_tl<Textures, Specular, true>(data, count, out);
	else
		xdev_convert_tl<Textures, Specular, false>(data, count, out);
}
#endif
