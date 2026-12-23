// avp360: o lugar de kernel/sys/win/client.cpp no Xbox 360. Mesmo laco do RunClientApp/StartClient do LithTech, sem
// janela nem fila de mensagens: o renderizador Xenos apresenta direto na tela e o controle e lido pelo input_xbox.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#include <exception>
struct XMallInfo { int arena, ordblks, smblks, hblks, hblkhd, usmblks, fsmblks, uordblks, fordblks, keepcost; };
extern "C" struct XMallInfo avp_mallinfo(void) __asm__("mallinfo");
// Paginas de 4 KB do titulo (mesmo layout de MM_QUERY_STATISTICS_RESULT do xsdk). Para ver quem come a memoria.
struct XMmSection { unsigned available, virt_total, virt_reserved, physical, pool, stack, image, heap, virt, ptable, cache; };
struct XMmStats { unsigned size, total_phys, kernel; XMmSection title, system; unsigned highest; };
extern "C" int MmQueryStatistics(struct XMmStats *s);
static void avp_memlog(const char *tag)
{
	struct XMmStats st;
	memset(&st, 0, sizeof st);
	st.size = sizeof st;
	if (MmQueryStatistics(&st) < 0)
		return;
	struct XMallInfo mi = avp_mallinfo();
	fprintf(stderr, "avp2: mem[%s] livre=%u KB fisica=%u KB heap_pg=%u KB virt=%u KB imagem=%u KB newlib usado=%u KB arena=%u KB disponivel_heap=%u KB\n", tag,
		st.title.available * 4, st.title.physical * 4, st.title.heap * 4, st.title.virt * 4, st.title.image * 4,
		(unsigned)mi.uordblks / 1024, (unsigned)mi.arena / 1024, (unsigned)mi.fordblks / 1024);
}
#include <pthread.h>
#include <unistd.h>
#include "xfcache.h"
#include "../d3d7/xdev.h"
extern "C" void avp360_message_box(const char *title, const char *text);	// xmsg.c
extern "C" void avp360_heap_report(const char *why);
extern "C" void avp360_mem_init(void);	// xmem.c
extern "C" void avp360_mem_stats(unsigned *reliefs, unsigned *failures);
#include "bdefs.h"
#include "de_memory.h"
#include "clientmgr.h"
#include "dsys_interface.h"
#include "render.h"
#include "../../build/proj/LT2/lithshared/stdlith/helpers.h"

#define MAX_RESTREES	20

// Os globais que o client.cpp original define.
int g_iStopAllocCount = -1;
uint32 g_CurRunIteration = 0;
uint32 g_EngineStartMS;
ClientGlob g_ClientGlob;

extern int g_bDebugStructBanks;
extern int32 g_CV_PlayDemoReps;

void DebugOut(const char *pMsg, ...);
void avp360_input_frame(bool bMenu);	// input_xbox.cpp

static unsigned long long frame_us()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return (unsigned long long)t.QuadPart;	// shim frequency: 1 MHz
}

// Five-second intervals, with a fresh window when entering/leaving gameplay so loading is not gameplay stutter.
static void frame_perf(unsigned long long start, bool playing)
{
	static unsigned long long window, total;
	static unsigned count, worst, over16, over33;
	static bool wasPlaying;
	const unsigned long long now = frame_us();
	if (!window || wasPlaying != playing)
	{
		window = now;
		total = 0;
		count = worst = over16 = over33 = 0;
		wasPlaying = playing;
		XDevPerf discard;
		xdev_perf_read(&discard);
		return;
	}
	const unsigned dt = (unsigned)(now - start);
	total += dt;
	count++;
	if (dt > worst) worst = dt;
	over16 += dt > 16667;
	over33 += dt > 33333;
	if (now - window >= 5000000)
	{
		XDevPerf gpu;
		xdev_perf_read(&gpu);
		fprintf(stderr, "avp2 perf: %s %.1f fps; update media=%.2f ms max=%.2f ms; >16.7ms=%u >33.3ms=%u/%u; "
			"espera GPU=%.1f ms present=%.1f ms; uploads=%u (%u KB) invalidacoes=%u\n", playing ? "jogo" : "menu/loading",
			(double)count * 1000000.0 / (double)(now - window), (double)total / count / 1000.0,
			worst / 1000.0, over16, over33, count, gpu.gpu_wait_us / 1000.0, gpu.present_wait_us / 1000.0,
			gpu.uploads, gpu.upload_kb, gpu.texture_invalidates);
		window = now;
		total = 0;
		count = worst = over16 = over33 = 0;
	}
}

// A linha de comando que o lithtech.exe recebia do launcher do AvP2. Os .rez ficam em game:\avp2\ (o diretorio de
// trabalho e ajustado pelo path.c do xsdk).
static char *g_XboxArgs[] = {
	(char *)"avp2.xex",
	(char *)"-rez", (char *)"avp2.rez",
	(char *)"-rez", (char *)"avp2l.rez",
	(char *)"-rez", (char *)"sounds.rez",
	(char *)"-rez", (char *)"avp2dll.rez",
	(char *)"-rez", (char *)"alien.rez", (char *)"-rez", (char *)"marine.rez", (char *)"-rez", (char *)"predator.rez",
		(char *)"-rez", (char *)"dialogue.rez", (char *)"-rez", (char *)"avp2sp.rez", (char *)"-rez", (char *)"avp2x.rez",
	(char *)"-rez", (char *)"avp2p1.rez",
	(char *)"-rez", (char *)"avp2p5.rez",
	(char *)"-rez", (char *)"custom",
	(char *)"-windowtitle", (char *)"Aliens vs Predator 2",
};
int __argc = sizeof(g_XboxArgs) / sizeof(g_XboxArgs[0]);
char **__argv = g_XboxArgs;

char *cl_FindArg(const char *pArgName, int argc, char **argv)
{
	char dashArg[256];
	sprintf(dashArg, "-%s", pArgName);
	for (int i = 0; i < argc; i++)
	{
		if (CHelpers::UpperStrcmp(argv[i], pArgName) || CHelpers::UpperStrcmp(argv[i], dashArg))
			return (i < argc - 1) ? argv[i + 1] : g_EmptyString;
	}
	return LTNULL;
}

char *cl_FindCommandLineArg(const char *pArgName)
{
	return cl_FindArg(pArgName, __argc, __argv);
}

LTBOOL StartClient(ClientGlob *pGlob, CmdLineArgs *pArgs)
{
	const char *resTrees[MAX_RESTREES];
	uint32 nResTrees = 0;
	char strVersion[32];

	pGlob->m_bHost = cl_FindArg("host", pArgs->m_Argc, pArgs->m_Argv) != NULL;
	pGlob->m_pWorldName = cl_FindArg("world", pArgs->m_Argc, pArgs->m_Argv);

	for (int i = 0; i < pArgs->m_Argc - 1 && nResTrees < MAX_RESTREES; i++)
	{
		if (stricmp(pArgs->m_Argv[i], "-rez") == 0)
			resTrees[nResTrees++] = pArgs->m_Argv[i + 1];
	}

	if (cl_FindArg("noinput", pArgs->m_Argc, pArgs->m_Argv))
		pGlob->m_bInputEnabled = LTFALSE;

	const char *pConfigFile = cl_FindArg("config", pArgs->m_Argc, pArgs->m_Argv);
	if (!pConfigFile)
		pConfigFile = "autoexec.cfg";

	uint32 initStartTime = timeGetTime();
	fprintf(stderr, "avp2: ClientMgr::Init...\n");
	LTRESULT initResult = pGlob->m_pClientMgr->Init(resTrees, nResTrees, pConfigFile, pArgs);
	if (initResult != LT_OK)
	{
		fprintf(stderr, "avp2: ClientMgr::Init falhou (0x%08X) resTrees=%u msg='%s'\n", (unsigned)initResult,
			(unsigned)nResTrees, pGlob->m_ExitMessage);
		return LTFALSE;
	}

	pGlob->m_pClientMgr->m_VersionInfo.GetString(strVersion, sizeof(strVersion));
	DebugOut("LithTech build %s initialized in %.2f seconds.\n", strVersion,
		(float)(timeGetTime() - initStartTime) / 1000.0f);
	return LTTRUE;
}

static int RunClientApp(CmdLineArgs *pArgs)
{
	ClientGlob *pGlob = &g_ClientGlob;
	memset(pGlob, 0, sizeof(*pGlob));

	if (cl_FindArg("DebugStructBanks", pArgs->m_Argc, pArgs->m_Argv))
		g_bDebugStructBanks = LTTRUE;

	LTBOOL bOutOfMemory = LTFALSE;
	if (setjmp(g_ClientGlob.m_MemoryJmp) != 0)
	{
		bOutOfMemory = LTTRUE;
		goto END_MAINLOOP;
	}

	avp360_mem_init();
	pGlob->m_bInputEnabled = LTTRUE;
	if (dsi_Init() != 0)
	{
		dsi_Term();
		fprintf(stderr, "avp2: dsi_Init falhou (ltmsg)\n");
		return -1;
	}

	pGlob->m_hInstance = (HINSTANCE)1;
	pGlob->m_WndClassName = (char *)"LithTech";
	pGlob->m_pClientMgr = cm_Init();
	pGlob->m_bClientActive = LTTRUE;
	pGlob->m_WndCaption = cl_FindArg("windowtitle", pArgs->m_Argc, pArgs->m_Argv);
	if (!pGlob->m_WndCaption)
		pGlob->m_WndCaption = "LithTech";
	pGlob->m_hMainWnd = (HWND)1;	// o renderizador Xenos ignora a janela

	if (StartClient(pGlob, pArgs))
	{
		pGlob->m_bProcessWindowMessages = LTTRUE;
		fprintf(stderr, "avp2: StartClient ok, entrando no loop\n");
		unsigned frame = 0;
		for (;;)
		{
			{
				// mallinfo percorre o heap inteiro: so de vez em quando (era a cada quadro).
				if (frame == 0 || (frame % 1200) == 0)
				{
					unsigned calls, disk, kb, wait, reliefs, failures;
					avp_memlog("loop");
					xfc_stats(&calls, &disk, &kb, &wait);
					avp360_mem_stats(&reliefs, &failures);
					fprintf(stderr, "avp2: arquivos: %u leituras, %u idas ao disco, %u KB, %u ms de espera; memoria: %u alivios, "
						"%u falhas\n", calls, disk, kb, wait, reliefs, failures);
#if defined(AVP2_HEAPPROF)
					if ((frame % 1800) == 0)
						avp360_heap_report("loop");
#endif
				}
			}
			frame++;
			// O controle (input_xbox.cpp): menus quando o jogo desliga a entrada (pausa, antes de um mapa).
			const unsigned long long updateStart = frame_us();
			avp360_input_frame(!pGlob->m_pClientMgr->m_bInputState);
			if (pGlob->m_pClientMgr->Update() != LT_OK)
				break;
			frame_perf(updateStart, pGlob->m_pClientMgr->m_bInputState != 0);
			MSG msg;
			// O shim so produz WM_QUIT (PostQuitMessage do jogo ao sair).
			if (PeekMessage(&msg, LTNULL, 0, 0, PM_REMOVE) && msg.message == WM_QUIT)
				break;
		}
	}

END_MAINLOOP:
	if (bOutOfMemory)
	{
		// avp360: o salto saiu do meio de qualquer coisa; desmontar o motor neste estado era o que travava o console.
		avp_memlog("sem memoria");
		avp360_message_box("Aliens versus Predator 2", "The game ran out of memory and has to close.\n"
			"Your saved games are safe.");
		_exit(1);
	}

	if (pGlob->m_ExitMessage[0])
	{
		r_TermRender(pGlob->m_pClientMgr, 2);
		dsi_MessageBox(pGlob->m_ExitMessage, pGlob->m_WndCaption);
	}

	pGlob->m_bProcessWindowMessages = LTFALSE;
	delete pGlob->m_pClientMgr;
	pGlob->m_pClientMgr = LTNULL;
	dsi_Term();
	return 0;
}

extern "C" void avp360_return_to_menu(void);

static int g_GameResult;

// Diagnostico (AVP2_TRACE): anel das ultimas funcoes do shell chamadas pela thread do jogo + vigia que o imprime.
static pthread_t g_TraceThread;
static volatile unsigned g_TraceIdx;
static volatile unsigned g_TraceRing[512];
extern "C" __attribute__((no_instrument_function)) void __cyg_profile_func_enter(void *fn, void *)
{
	if (pthread_self() == g_TraceThread)
		g_TraceRing[g_TraceIdx++ & 511] = (unsigned)fn;
}
extern "C" __attribute__((no_instrument_function)) void __cyg_profile_func_exit(void *fn, void *)
{
	if (pthread_self() == g_TraceThread)
		g_TraceRing[g_TraceIdx++ & 511] = ((unsigned)fn) | 1u;	// bit 0 = saida
}

__attribute__((unused)) static void *TraceWatchdog(void *)
{
	for (int round = 0; round < 6; round++)
	{
		Sleep(25000);
		// Perfil por amostragem: 400 amostras da ultima funcao chamada (bit 0 = saida, ignorado).
		{
			static unsigned hist[64][2];
			int nh = 0;
			for (int s = 0; s < 400; s++)
			{
				unsigned a = g_TraceRing[(g_TraceIdx - 1) & 511] & ~1u;
				int k = 0;
				while (k < nh && hist[k][0] != a)
					k++;
				if (k == nh && nh < 64)
					hist[nh++][0] = a, hist[k][1] = 0;
				if (k < nh)
					hist[k][1]++;
				Sleep(10);
			}
			for (int pass = 0; pass < 8; pass++)
			{
				int best = -1;
				for (int k = 0; k < nh; k++)
					if (hist[k][1] && (best < 0 || hist[k][1] > hist[best][1]))
						best = k;
				if (best < 0)
					break;
				fprintf(stderr, "avp2: perfil %d: %08x x%u\n", round, hist[best][0], hist[best][1]);
				hist[best][1] = 0;
			}
		}
		unsigned idx = g_TraceIdx;
		fprintf(stderr, "avp2: vigia %d: %u chamadas; ultimas:", round, idx);
		for (unsigned i = idx > 500 ? idx - 500 : 0; i < idx; i++)
			fprintf(stderr, " %08x", g_TraceRing[i & 511]);
		fprintf(stderr, "\n");
	}
	return NULL;
}

// Diagnostico: ao abortar por excecao nao tratada, imprime enderecos de codigo (0x82......) achados nos quadros da pilha,
// para resolver com addr2line no ELF.
static void AvpTerminate()
{
	uintptr_t sp = (uintptr_t)__builtin_frame_address(0);
	fprintf(stderr, "avp2: terminate; pilha:");
	for (int fr = 0; fr < 40 && sp > 0x70000000u; fr++)
	{
		for (int off = 0; off <= 48; off += 4)
		{
			uintptr_t w = *(uintptr_t *)(sp + off);
			if (w >= 0x82000000u && w < 0x84000000u)
				fprintf(stderr, " %08x", (unsigned)w);
		}
		uintptr_t next = *(uintptr_t *)sp;
		if (next <= sp)
			break;
		sp = next;
	}
	fprintf(stderr, "\n");
	abort();
}

static void *GameThread(void *)
{
	std::set_terminate(AvpTerminate);
	g_TraceThread = pthread_self();
#if defined(AVP2_TRACE)
	{
		pthread_t wd;
		if (pthread_create(&wd, NULL, TraceWatchdog, NULL) == 0)
			pthread_detach(wd);
	}
#endif
	CmdLineArgs args;
	args.m_Argc = __argc;
	args.m_Argv = __argv;
	args.m_pArgBuffer = LTNULL;

	g_EngineStartMS = timeGetTime();
	g_GameResult = RunClientApp(&args);
	while (g_CV_PlayDemoReps > 1 && ++g_CurRunIteration < (uint32)g_CV_PlayDemoReps)
		g_GameResult = RunClientApp(&args);
	return NULL;
}

// A thread principal de um .xex do xsdk tem 1 MB de pilha; o LithTech e o d3d.ren foram feitos para a do PC e tem
// arrays grandes na pilha. O jogo roda numa thread de 16 MB.
int main(int, char **)
{
	fprintf(stderr, "avp2: build debug-v20 (%s %s); textures=HIGH (base mip, hardware limit only)\n", __DATE__, __TIME__);
	// Os .rez, o autoexec.cfg e as DLLs de recursos ficam em game:\avp2\; o resto do jogo usa caminhos relativos.
	// Standalone: os dados ficam ao lado do default.xex (game:\). Se existir game:\avp2 (pasta do menu), usa ela.
	if (FILE *stamp = fopen("game:\\avp2-v20-debug.txt", "w"))
	{
		fprintf(stamp, "AVP2 debug-v20 %s %s\n", __DATE__, __TIME__);
		fclose(stamp);
	}
	if (chdir("game:\\avp2") != 0 && chdir("game:\\") != 0)
		fprintf(stderr, "avp2: nao consegui entrar na pasta do jogo\n");
	pthread_attr_t attr;
	pthread_t thread;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 16u * 1024u * 1024u);
	if (pthread_create(&thread, &attr, GameThread, NULL) == 0)
		pthread_join(thread, NULL);
	else
		GameThread(NULL);
	pthread_attr_destroy(&attr);

	// Standalone: ao sair do jogo, so sai (nao lanca o menu).
	return g_GameResult;
}
