/* avp360: caixa de mensagem do console (a do sistema, XamShowMessageBoxUI) para os erros que no PC abriam uma janela:
 * falta de memoria, arquivo .rez faltando. Sem isto o jogo so voltava para a dashboard sem dizer nada. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "xsdk/xam.h"
#include "../d3d7/xdev.h"
#include "xaudio.h"

enum { CHARS = 512, STEP_MS = 16, LIMIT_MS = 60000 };

static void widen(uint16_t out[CHARS], const char *s)
{
	unsigned n = 0;
	for (; s && *s && n < CHARS - 1; s++)
		out[n++] = (unsigned char)*s;
	out[n] = 0;
}

void avp360_message_box(const char *title, const char *text)
{
	static uint16_t wtitle[CHARS], wtext[CHARS], wok[CHARS];
	static XAM_OVERLAPPED ov;	/* estatico: o XAM escreve nele ate terminar, mesmo se a espera desistir */
	static uint32_t pressed;
	static int busy;
	fprintf(stderr, "avp2: mensagem: %s: %s\n", title ? title : "", text ? text : "");
	if (busy || !xdev_is_open())	/* sem video o sistema nao tem onde desenhar a caixa */
		return;
	busy = 1;
	widen(wtitle, title);
	widen(wtext, text);
	widen(wok, "OK");
	const uint16_t *const buttons[1] = { wok };
	uint32_t user;
	char tag[XSDK_XAM_GAMERTAG_BYTES];
	if (xsdk_xam_signed_in_user(&user, tag) != 0)
		user = 0xffu;	/* qualquer controle */
	uint32_t result = xsdk_xam_message_box(user, wtitle, wtext, buttons, 1, &pressed, &ov);
	for (int ms = 0; result == ERROR_IO_PENDING && ms < LIMIT_MS; ms += STEP_MS) {
		xdev_present();	/* a caixa so aparece enquanto o jogo apresenta quadros */
		xthread_sleep(STEP_MS);
		result = xsdk_xam_wait(&ov, 0, NULL);
		if (result == ERROR_IO_INCOMPLETE)
			result = ERROR_IO_PENDING;
	}
	if (result != ERROR_IO_PENDING)
		busy = 0;
}