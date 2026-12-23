/* avp360: incluido antes de todo arquivo do AvP2 (-include). Ajustes de plataforma para xsdk/PowerPC. */
#ifndef AVP2_XBOX_PREFIX_H
#define AVP2_XBOX_PREFIX_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/* Convencoes de chamada e extensoes do MSVC que nao fazem sentido no PowerPC. */
#define __cdecl
#define __stdcall
#define __fastcall
#define _cdecl
#define _stdcall
#define __forceinline inline
#define __declspec(x)
#define __int64 long long
#define __int32 int
#define __int16 short
#define __int8 char

/* No MSVC isto vem de stdlib.h/string.h/math.h, que o LithTech inclui sem windows.h; aqui vem tudo de uma vez. */
#include "windows.h"
#include "winsock2.h"
#include "objbase.h"
#include <math.h>
#define _isnan isnan
#define _finite isfinite
#define _hypot hypot
#ifdef __cplusplus
#include <algorithm>
using std::min;
using std::max;
/* O VC6 deixava passar um temporario para um parametro T& (e const_cast de temporario). AVP360_LV faz o mesmo:
 * o temporario vive ate o fim da expressao inteira, como no VC6. */
template <class T> inline T &AVP360_LV(const T &t) { return const_cast<T &>(t); }
/* A tela 2D do jogo (HUD, menus, textos): 16:9 com a altura para a qual a interface foi feita. O renderizador amplia
 * para 1280x720 (d3d7/xdev.h, XDEV_UI_W/H). */
enum { AVP360_UI_W = 853, AVP360_UI_H = 480 };
/* Widescreen "Hor+": o jogo da o campo horizontal para 4:3; em 16:9 ele cresce e o vertical fica. */
inline float avp360_WideFov(float fovX, float w, float h)
{
	return h > 0.0f && w / h > 1.4f ? 2.0f * (float)atan(tan(fovX * 0.5f) * (w / h) * 0.75f) : fovX;
}
#endif
#ifdef __cplusplus
extern "C" {
#endif
extern int __argc;
extern char **__argv;
#ifdef __cplusplus
}
#endif

/* Passo a passo do carregamento: cada linha do log e uma escrita no disco do console, no meio do loading. */
#if defined(AVP2_TRACE_LOG)
#define avp360_trace(...) fprintf(stderr, __VA_ARGS__)
#else
#define avp360_trace(...) ((void)0)
#endif
#endif
