// avp360: o lugar de kernel/sys/win/input.cpp (DirectInput) e net/sys/win/udpdriver.cpp (rede).
//
// Entrada: o controle do Xbox 360 aciona as acoes do jogo pelo nome (as do "AddAction Nome codigo" do autoexec.cfg),
// sem passar por teclas: assim o mapeamento nao depende dos binds de teclado do PC, que nem trazem todas as acoes.
// O analogico direito vira os eixos do mouse (Axis1/Axis2, codigos -1 e -2: os axisOffsets do motor).
// Nos menus (o jogo desliga a entrada: SetInputState(FALSE) na pausa e antes de um mapa) o controle vira teclas para o
// OnKeyDown do jogo: direcional/analogico = setas, A = Enter, B = Esc. Start e sempre Esc (abre e fecha o menu).
//
//   Analogico esquerdo: andar/desviar     Analogico direito: mirar     RT: atirar     LT: tiro alternativo
//   A: pular   B: agachar   X: recarregar   Y: usar   LB/RB: arma anterior/proxima
//   Direcional: cima proxima visao, baixo lanterna/sinalizador, esquerda MediComp, direita energia (Predador)
//   L3: andar nas paredes (Alien)   R3: zoom   Back: placar
//
// Rede: so o driver "local" (jogo de um jogador); udp_CreateDriver devolve nulo e o CNetMgr segue sem ele.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "bdefs.h"
#include "input.h"
#include "dsys_interface.h"
#include "xpad.h"
#include "../include/controller_options.h"

class CBaseDriver;
CBaseDriver *udp_CreateDriver() { return LTNULL; }


static int optLoaded, optLanguage, optSpecies=1;
static int optLayout[3], optMap[3][14];
static const int defaultMap[14]={9,8,16,17,18,19,51,24,29,28,26,20,42,48};
static const char *buttonNames[14]={"A","B","X","Y","LB","RB","D-pad Up","D-pad Down","D-pad Left","D-pad Right","LS","RS","Back + X","Back + B"};
static void loadOptions() {
 if(optLoaded)return;
 optLoaded=1;
 for(int p=0;p<3;p++)for(int i=0;i<14;i++)optMap[p][i]=defaultMap[i];
 optMap[0][12]=27;
 FILE*f=fopen("game:\\controller.cfg","r");
 if(!f)return;
 int p,i,v;
 while(fscanf(f,"%d %d %d",&p,&i,&v)==3){
  if(p==-1&&i==-1&&v>=0&&v<3)optLanguage=v;
  else if(p>=0&&p<3&&i>=0&&i<14&&v>=0&&v<255)optMap[p][i]=v;
  else if(p>=0&&p<3&&i==-1&&v>=0&&v<3)optLayout[p]=v;
 }
 fclose(f);
}
extern "C" int avp360_option(int p,int i) {
 loadOptions();
 if(p<0)return optLanguage;
 if(p>2)return 0;
 return i<0?optLayout[p]:(i<14?optMap[p][i]:0);
}
extern "C" void avp360_set_option(int p,int i,int v) {
 loadOptions();
 if(p<0){if(v<0||v>2)return;optLanguage=v;}
 else if(p<3&&i==-1&&v>=0&&v<3){
  optLayout[p]=v;
  if(v<2){for(int j=0;j<14;j++)optMap[p][j]=defaultMap[j];
   if(p==0)optMap[p][12]=27;
   if(p==0)optMap[p][12]=27;
   if(v==1){optMap[p][0]=8;optMap[p][1]=9;optMap[p][2]=17;optMap[p][3]=16;}}
 }else if(p>=0&&p<3&&i>=0&&i<14&&v>=0&&v<255){optMap[p][i]=v;optLayout[p]=2;}
 else return;
 FILE*f=fopen("game:\\controller.cfg","w");
 if(!f){fprintf(stderr,"avp2: controller.cfg write failed\n");return;}
 fprintf(f,"-1 -1 %d\n",optLanguage);
 for(int a=0;a<3;a++){fprintf(f,"%d -1 %d\n",a,optLayout[a]);for(int b=0;b<14;b++)fprintf(f,"%d %d %d\n",a,b,optMap[a][b]);}
 fclose(f);
}
extern "C" void avp360_species(int s){
 if(s<0||s>2)return;
 optSpecies=s;
 static int logged=-1;
 if(logged==s)return;
 const char *paths[]={"game:\\alien-debug.log","game:\\marine-debug.log","game:\\predator-debug.log"};
 fflush(stderr);
 if(freopen(paths[s],"a",stderr)){
  setvbuf(stderr,NULL,_IOLBF,0);
  fprintf(stderr,"\navp2 debug-v20 campaign=%d time=%lu\n",s,(unsigned long)timeGetTime());
  logged=s;
 }
}
extern "C" const char *avp360_button(int cmd){
 loadOptions();
 for(int i=0;i<14;i++)if(optMap[optSpecies][i]==cmd)return buttonNames[i];
 if(cmd==14)return "RT";
 if(cmd==15)return "LT";
 if(cmd==21)return "Back + LT";
 if(cmd==72)return "Back";
 if(cmd==74)return "Back + LS";
 if(cmd==49)return "Back + RS";
 if(cmd==41)return "Back + D-pad Down";
 if(cmd==40)return "Back + D-pad Up";
 return "Unassigned";
}
// ---------------------------------------------------------------- estado

struct XAction
{
	char name[48];
	int code;
};

static XAction g_Actions[256];
static int g_nActions;
static unsigned g_ActionRevision = 1;
static LTBOOL g_bInputInitted = LTFALSE;
static XPadState g_Pad;
static bool g_bMenu = true;
static DWORD g_LastReadMS;

// Mira, por segundo com o analogico no fim do curso. O jogo (Shared/PlayerMovement.cpp) gira offset * 90 graus e
// inclina offset * 45 graus: 1.7 = ~150 graus/s de giro, 2.0 = 90 graus/s de inclinacao.
static const float kYawSpeed = 1.7f, kPitchSpeed = 2.0f;
// Ajuste de sensibilidade do menu e do zoom (CGameClientShell::SetMouseSensitivityScale).
static float g_LookScale = 1.0f;
extern "C" void avp360_look_scale(float scale) { g_LookScale = scale; }
static const float kDeadZone = 7849.0f;	// XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE

// Os codigos do autoexec.cfg do AvP2, para quando ele ainda nao existe (o jogo o escreve ao sair).
static const XAction kDefaultActions[] = {
	{ "Run", 7 }, { "CenterView", 12 }, { "Forward", 0 }, { "Backward", 1 }, { "StrafeLeft", 5 }, { "StrafeRight", 6 }, { "Duck", 8 }, { "Jump", 9 },
	{ "Fire", 14 }, { "AltFire", 15 }, { "Reload", 16 }, { "Activate", 17 }, { "PrevWeapon", 18 },
	{ "NextWeapon", 19 }, { "ZoomIn", 20 }, { "TorchSelect", 24 }, { "WallWalkToggle", 26 }, { "EnergySift", 28 },
	{ "MediComp", 29 }, { "NextVision", 51 }, { "ScoreDisplay", 72 },
};

static int action_code(const char *name)
{
	for (int i = 0; i < g_nActions; i++)
		if (stricmp(g_Actions[i].name, name) == 0)
			return g_Actions[i].code;
	for (size_t i = 0; i < sizeof kDefaultActions / sizeof kDefaultActions[0]; i++)
		if (stricmp(kDefaultActions[i].name, name) == 0)
			return kDefaultActions[i].code;
	return 0x7fffffff;
}

static float stick(int16_t v)
{
	float f = (float)v;
	float s = f < 0 ? -1.0f : 1.0f;
	f = fabsf(f);
	if (f < kDeadZone)
		return 0.0f;
	f = (f - kDeadZone) / (32767.0f - kDeadZone);
	if (f > 1.0f)
		f = 1.0f;
	return s * f * f;	// curva quadratica: precisao perto do centro
}

// ---------------------------------------------------------------- teclas (menus)

static void push_key(DWORD vk, bool down)
{
	ClientGlob *g = &g_ClientGlob;
	if (down)
	{
		if (g->m_nKeyDowns < MAX_KEYBUFFER)
		{
			g->m_KeyDowns[g->m_nKeyDowns] = vk;
			g->m_KeyDownReps[g->m_nKeyDowns] = 1;
			g->m_nKeyDowns++;
		}
	}
	else if (g->m_nKeyUps < MAX_KEYBUFFER)
	{
		g->m_KeyUps[g->m_nKeyUps++] = vk;
	}
}

// Uma tecla do controle: aperto, soltura e repeticao (como o teclado: 400 ms, depois a cada 90 ms).
struct XKey
{
	DWORD vk;
	bool down;
	DWORD next;
};

static void key_state(XKey *k, bool on, bool repeat, DWORD now)
{
	if (on && !k->down)
	{
		push_key(k->vk, true);
		k->next = now + 400;
	}
	else if (on && repeat && now >= k->next)
	{
		push_key(k->vk, true);
		k->next = now + 90;
	}
	else if (!on && k->down)
	{
		push_key(k->vk, false);
	}
	k->down = on;
}

extern "C" int avp360_in_menu(void) { return g_bMenu ? 1 : 0; }

// As dicas A/B so fazem sentido nos menus: o shell as desliga ao carregar uma fase e durante o jogo.
static volatile int g_Hints = 1;
extern "C" void avp360_hints(int on) { g_Hints = on; }
extern "C" int avp360_hints_on(void) { return g_Hints; }

// Chamado pelo laco principal (client_xbox.cpp) uma vez por quadro, antes do CClientMgr::Update.
void avp360_input_frame(bool bMenu)
{
	static XKey up = { VK_UP }, down = { VK_DOWN }, left = { VK_LEFT }, right = { VK_RIGHT };
	static XKey enter = { VK_RETURN }, back = { VK_ESCAPE }, start = { VK_ESCAPE };
 static XKey dismiss = { VK_SPACE };
	const DWORD now = timeGetTime();

	xpad_read(&g_Pad);
	g_bMenu = bMenu;

	// Teste automatizado (Xenia sem controle): game:\autoinput.txt com linhas "<ms> <BOTAO> [duracao_ms]" (UP DOWN LEFT
	// RIGHT A B START X Y); o tempo conta a partir do primeiro quadro. Sobrepoe o controle.
	{
		enum { XPAD_RT_TEST = 0x10000 };
		struct Ev { DWORD t, dur; unsigned btn; };
		static Ev ev[256];
		static int n = -1;
		static DWORD t0;
		if (n < 0)
		{
			n = 0;
			t0 = now;
			FILE *f = fopen("game:\\autoinput.txt", "r");
			char name[32];
			unsigned t, d;
			while (f && n < 256)
			{
				d = 200;
				char line[128];
				if (!fgets(line, sizeof line, f)) break;
				if (sscanf(line, "%u %31s %u", &t, name, &d) < 2) continue;
				static const struct { const char *s; unsigned b; } map[] = { { "UP", XPAD_UP }, { "DOWN", XPAD_DOWN },
					{ "LEFT", XPAD_LEFT }, { "RIGHT", XPAD_RIGHT }, { "A", XPAD_A }, { "B", XPAD_B },
					{ "BACK", XPAD_BACK }, { "RS", XPAD_RTHUMB }, { "LT", 0x100000 }, { "START", XPAD_START }, { "X", XPAD_X }, { "Y", XPAD_Y }, { "MOVE", 0x400 }, { "LOOK", 0x800 }, { "LOOKLEFT", 0x20000 }, { "STRAFELEFT", 0x40000 }, { "STRAFERIGHT", 0x80000 }, { "FIRE", XPAD_RT_TEST } };
				unsigned bt = 0;
				for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
					if (strcmp(map[i].s, name) == 0)
						bt = map[i].b;
				ev[n].t = t;
				ev[n].dur = d;
				ev[n].btn = bt;
				n++;
			}
			if (f)
				fclose(f);
			if (n)
				fprintf(stderr, "avp2: autoinput: %d eventos\n", n);
		}
		if (n > 0)
		{
			unsigned bt = 0;
			for (int i = 0; i < n; i++)
				if (now - t0 >= ev[i].t && now - t0 < ev[i].t + ev[i].dur)
					bt |= ev[i].btn;
			g_Pad.connected = true;
			g_Pad.buttons = (uint16_t)(bt & ~0xc00u);
			g_Pad.rt = (bt & XPAD_RT_TEST) ? 255 : 0;
            g_Pad.lt = (bt & 0x100000) ? 255 : 0;
			g_Pad.ly = (bt & 0x400) ? 31000 : 0;
			g_Pad.rx = (bt & 0x800) ? 22000 : (bt & 0x20000) ? -22000 : 0;
            g_Pad.lx = (bt & 0x40000) ? -31000 : (bt & 0x80000) ? 31000 : 0;
		}
	}

	const uint16_t b = g_Pad.connected ? g_Pad.buttons : 0;
	key_state(&start, (b & XPAD_START) != 0, false, now);
 key_state(&dismiss,(!bMenu || !g_Hints) && (b & XPAD_BACK) && (b & XPAD_Y),false,now);

	const bool m = bMenu && g_Pad.connected;
	key_state(&up, m && ((b & XPAD_UP) || g_Pad.ly > 20000), true, now);
	key_state(&down, m && ((b & XPAD_DOWN) || g_Pad.ly < -20000), true, now);
	key_state(&left, m && ((b & XPAD_LEFT) || g_Pad.lx < -20000), true, now);
	key_state(&right, m && ((b & XPAD_RIGHT) || g_Pad.lx > 20000), true, now);
	key_state(&enter, m && (b & XPAD_A), false, now);
	key_state(&back, m && (b & XPAD_B), false, now);
}

// ---------------------------------------------------------------- InputMgr

static LTBOOL xi_Init(InputMgr *, ConsoleState *) { g_bInputInitted = LTTRUE; return LTTRUE; }
static void xi_Term(InputMgr *) { g_bInputInitted = LTFALSE; }
static LTBOOL xi_IsInitted(InputMgr *) { return g_bInputInitted; }
static void xi_ListDevices(InputMgr *) { dsi_ConsolePrint("Xbox 360 Controller"); }
static long xi_PlayJoystickEffect(InputMgr *, char *, float, float) { return 0; }

static void xi_ReadInput(InputMgr *, uint8 *pActionsOn, float axisOffsets[3])
{
	axisOffsets[0] = axisOffsets[1] = axisOffsets[2] = 0.0f;
	const DWORD now = timeGetTime();
	float dt = g_LastReadMS ? (now - g_LastReadMS) / 1000.0f : 0.0f;
	g_LastReadMS = now;
	if (dt > 0.1f)
		dt = 0.1f;
	if (g_bMenu || !g_Pad.connected)
		return;

	const uint16_t b = g_Pad.buttons;
	struct { const char *action; bool on; } map[] = {
		{ "Forward", g_Pad.ly > 10000 },
		{ "Backward", g_Pad.ly < -10000 },
		{ "StrafeLeft", g_Pad.lx < -10000 },
		{ "StrafeRight", g_Pad.lx > 10000 },
		{ "Fire", g_Pad.rt > 64 },
		{ "AltFire", g_Pad.lt > 64 && !(b & XPAD_BACK) },
		{ "Jump", (b & XPAD_A) != 0 },
		{ "Duck", (b & XPAD_B) != 0 },
		{ "Reload", (b & XPAD_X) != 0 },
		{ "Activate", (b & XPAD_Y) != 0 },
		{ "NextWeapon", (b & XPAD_RB) != 0 },
		{ "PrevWeapon", (b & XPAD_LB) != 0 },
		{ "NextVision", (b & XPAD_UP) != 0 },
		{ "TorchSelect", (b & XPAD_DOWN) != 0 },
		{ "MediComp", (b & XPAD_LEFT) != 0 },
		{ "EnergySift", (b & XPAD_RIGHT) != 0 },
		{ "WallWalkToggle", (b & XPAD_LTHUMB) != 0 },
		{ "ZoomIn", (b & XPAD_RTHUMB) != 0 },
		// Correr: empurrando o analogico esquerdo quase ate o fim (o PC andava e corria com Shift).
		{ "Run", g_Pad.lx * (int)g_Pad.lx / 1000 + g_Pad.ly * (int)g_Pad.ly / 1000 > 800000 },
		{ "CenterView", (b & XPAD_START) != 0 && (b & XPAD_BACK) != 0 },
		{ "ScoreDisplay", (b & XPAD_BACK) != 0 && !(b & (XPAD_X | XPAD_B | XPAD_Y | XPAD_LTHUMB | XPAD_RTHUMB | XPAD_UP | XPAD_DOWN)) && g_Pad.lt<=64 },
	};
	loadOptions();
	const bool modifier=(b & XPAD_BACK)!=0;
	const bool pressed[14]={
	 (b&XPAD_A)!=0,(b&XPAD_B)!=0&&!modifier,(b&XPAD_X)!=0&&!modifier,(b&XPAD_Y)!=0&&!modifier,
	 (b&XPAD_LB)!=0,(b&XPAD_RB)!=0,(b&XPAD_UP)!=0&&!modifier,(b&XPAD_DOWN)!=0&&!modifier,
	 (b&XPAD_LEFT)!=0,(b&XPAD_RIGHT)!=0,(b&XPAD_LTHUMB)!=0&&!modifier,(b&XPAD_RTHUMB)!=0&&!modifier,
	 modifier&&(b&XPAD_X),modifier&&(b&XPAD_B)};
 if(modifier&&(b&XPAD_LTHUMB))pActionsOn[74]=1;
 if(modifier&&(b&XPAD_RTHUMB))pActionsOn[49]=1;
 if(modifier&&g_Pad.lt>64)pActionsOn[21]=1;
 if(modifier&&(b&XPAD_DOWN))pActionsOn[41]=1;
 if(modifier&&(b&XPAD_UP))pActionsOn[40]=1;
	for(int i=0;i<14;i++)if(pressed[i])pActionsOn[optMap[optSpecies][i]]|=1;
	for(unsigned i=6;i<=17;i++)map[i].on=false;
	static int codes[sizeof map / sizeof map[0]];
	static unsigned revision;
	if (revision != g_ActionRevision) {
		for (size_t i = 0; i < sizeof map / sizeof map[0]; ++i)
			codes[i] = action_code(map[i].action);
		revision = g_ActionRevision;
	}
	for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
	{
		if (!map[i].on)
			continue;
		int code = codes[i];
		if (code >= 0 && code < 255)
			pActionsOn[code] |= 1;
	}

	// Mira: como o mouse (Axis1 = x -> axisOffsets[0], Axis2 = y -> [1]; y do mouse cresce para baixo).
	axisOffsets[0] = stick(g_Pad.rx) * kYawSpeed * g_LookScale * dt;
	axisOffsets[1] = -stick(g_Pad.ry) * kPitchSpeed * g_LookScale * dt;
}

static LTBOOL xi_FlushInputBuffers(InputMgr *) { return LTTRUE; }
static LTRESULT xi_ClearInput() { return LT_OK; }

static void xi_AddAction(InputMgr *, char *pActionName, int actionCode)
{
	if (!pActionName)
		return;
	++g_ActionRevision;
	for (int i = 0; i < g_nActions; i++)
	{
		if (stricmp(g_Actions[i].name, pActionName) == 0)
		{
			g_Actions[i].code = actionCode;
			return;
		}
	}
	if (g_nActions < (int)(sizeof g_Actions / sizeof g_Actions[0]))
	{
		strncpy(g_Actions[g_nActions].name, pActionName, sizeof g_Actions[0].name - 1);
		g_Actions[g_nActions].name[sizeof g_Actions[0].name - 1] = 0;
		g_Actions[g_nActions].code = actionCode;
		g_nActions++;
	}
}

// Os binds de teclado/mouse/joystick do PC sao aceitos e ignorados: o controle usa o mapeamento acima.
static LTBOOL xi_EnableDevice(InputMgr *, char *) { return LTTRUE; }
static LTBOOL xi_ClearBindings(InputMgr *, char *, char *) { return LTTRUE; }
static LTBOOL xi_AddBinding(InputMgr *, char *, char *, char *, float, float) { return LTTRUE; }
static LTBOOL xi_ScaleTrigger(InputMgr *, char *, char *, float, float, float, float) { return LTTRUE; }
static DeviceBinding *xi_GetDeviceBindings(uint32) { return LTNULL; }
static void xi_FreeDeviceBindings(DeviceBinding *) {}
static LTBOOL xi_StartDeviceTrack(InputMgr *, uint32, uint32) { return LTTRUE; }
static LTBOOL xi_TrackDevice(DeviceInput *, uint32 *pnInOut) { if (pnInOut) *pnInOut = 0; return LTTRUE; }
static LTBOOL xi_EndDeviceTrack() { return LTTRUE; }
static DeviceObject *xi_GetDeviceObjects(uint32) { return LTNULL; }
static void xi_FreeDeviceObjects(DeviceObject *) {}
static LTBOOL xi_GetDeviceName(uint32, char *pStrBuffer, uint32 nBufferSize)
{
	if (pStrBuffer && nBufferSize)
	{
		strncpy(pStrBuffer, "Xbox 360 Controller", nBufferSize - 1);
		pStrBuffer[nBufferSize - 1] = 0;
	}
	return LTTRUE;
}
static LTBOOL xi_IsDeviceEnabled(char *) { return LTTRUE; }
static LTBOOL xi_ShowDeviceObjects(char *) { return LTTRUE; }
static LTBOOL xi_ShowInputDevices() { return LTTRUE; }

static InputMgr g_XboxInputMgr = {
	xi_Init, xi_Term, xi_IsInitted, xi_ListDevices, xi_PlayJoystickEffect, xi_ReadInput, xi_FlushInputBuffers,
	xi_ClearInput, xi_AddAction, xi_EnableDevice, xi_ClearBindings, xi_AddBinding, xi_ScaleTrigger,
	xi_GetDeviceBindings, xi_FreeDeviceBindings, xi_StartDeviceTrack, xi_TrackDevice, xi_EndDeviceTrack,
	xi_GetDeviceObjects, xi_FreeDeviceObjects, xi_GetDeviceName, xi_IsDeviceEnabled, xi_ShowDeviceObjects,
	xi_ShowInputDevices,
};

LTRESULT input_GetManager(InputMgr **pMgr)
{
	*pMgr = &g_XboxInputMgr;
	return LT_OK;
}

void input_SaveBindings(FILE *) {}
