from pathlib import Path
import subprocess
s=Path('platform/xbox360/avp2/xbox/input_xbox.cpp').read_text()
a=s.index('static int optLoaded');b=s.index('// ---------------------------------------------------------------- teclas (menus)',a)
body=s[a:b]
c=s.index('static void xi_ReadInput(');d=s.index('static LTBOOL xi_FlushInputBuffers',c)
prefix='''#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <cassert>
#include <strings.h>
#include "/mnt/c/PortXbox360/platform/xbox360/avp2/xbox/xpad.h"
using DWORD=uint32_t;using uint8=uint8_t;using LTBOOL=int;
enum{LTFALSE=0,LTTRUE=1}; struct InputMgr{};
unsigned long timeGetTime(){static unsigned long t; return t+=16;}
#define stricmp strcasecmp
'''
test='''
int main(){
 remove("game:\\\\controller.cfg");avp360_species(1);g_bMenu=false;g_Pad.connected=1;
 uint8 actions[256]={};float axes[3];
 g_Pad.buttons=XPAD_Y;xi_ReadInput(nullptr,actions,axes);assert(actions[17]&&!actions[16]);
 assert(!strcmp(avp360_button(17),"Y"));
 avp360_set_option(1,2,17);avp360_set_option(1,3,16);
 memset(actions,0,sizeof actions);g_Pad.buttons=XPAD_X;xi_ReadInput(nullptr,actions,axes);
 assert(actions[17]&&!actions[16]);assert(!strcmp(avp360_button(17),"X"));
 memset(actions,0,sizeof actions);g_Pad.buttons=XPAD_Y;xi_ReadInput(nullptr,actions,axes);
 assert(actions[16]&&!actions[17]);
 memset(actions,0,sizeof actions);g_Pad.buttons=XPAD_BACK|XPAD_X;xi_ReadInput(nullptr,actions,axes);
 assert(actions[42]&&!actions[17]&&!actions[16]);
 memset(actions,0,sizeof actions);g_bMenu=true;g_Pad.buttons=XPAD_X;xi_ReadInput(nullptr,actions,axes);
 assert(!actions[17]);
 remove("game:\\\\controller.cfg");
 puts("PASS actual xi_ReadInput: Y Activate, remapped X Activate, Y Reload, Back+X hacking, menu gating");
}
'''
Path('/tmp/input20.cpp').write_text(prefix+body+s[c:d]+test)
subprocess.run(['g++','-fsanitize=address,undefined','-O1','/tmp/input20.cpp','-o','/tmp/input20'],check=True)
subprocess.run(['/tmp/input20'],cwd='/tmp',check=True)
