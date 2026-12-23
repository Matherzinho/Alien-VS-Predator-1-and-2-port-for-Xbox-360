#ifndef AVP360_SURFACE_COPY_H
#define AVP360_SURFACE_COPY_H
#include <stdint.h>
#include <string.h>

// Unscaled, unkeyed blits: clip once and copy rows. A self-blit must preserve source rows when regions overlap.
template<class Rect>
static bool xsurface_copy_rows(uint8_t *dst, uint32_t width, uint32_t height, uint32_t pitch,
	const uint8_t *src, uint32_t sourceWidth, uint32_t sourceHeight, uint32_t sourcePitch,
	uint32_t bytesPerPixel, const Rect &s, const Rect &d)
{
	int64_t x0 = 0, y0 = 0, x1 = (int64_t)d.right - d.left, y1 = (int64_t)d.bottom - d.top;
	if (-(int64_t)d.left > x0) x0 = -(int64_t)d.left;
	if (-(int64_t)s.left > x0) x0 = -(int64_t)s.left;
	if (-(int64_t)d.top > y0) y0 = -(int64_t)d.top;
	if (-(int64_t)s.top > y0) y0 = -(int64_t)s.top;
	if ((int64_t)width - d.left < x1) x1 = (int64_t)width - d.left;
	if ((int64_t)sourceWidth - s.left < x1) x1 = (int64_t)sourceWidth - s.left;
	if ((int64_t)height - d.top < y1) y1 = (int64_t)height - d.top;
	if ((int64_t)sourceHeight - s.top < y1) y1 = (int64_t)sourceHeight - s.top;
	if (!dst || !src || !bytesPerPixel || x0 >= x1 || y0 >= y1) return false;
	const size_t bytes = (size_t)(x1 - x0) * bytesPerPixel;
	const bool reverse = dst == src && d.top > s.top;
	for (int64_t n = 0; n < y1 - y0; n++)
	{
		const int64_t y = reverse ? y1 - 1 - n : y0 + n;
		memmove(dst + (size_t)(d.top + y) * pitch + (size_t)(d.left + x0) * bytesPerPixel,
			src + (size_t)(s.top + y) * sourcePitch + (size_t)(s.left + x0) * bytesPerPixel, bytes);
	}
	return true;
}
#endif
