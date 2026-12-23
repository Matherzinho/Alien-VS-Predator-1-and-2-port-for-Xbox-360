from pathlib import Path
import subprocess
s=Path("platform/xbox360/avp2/xbox/input_xbox.cpp").read_text()
a=s.index("static int optLoaded");b=s.index("// ---------------------------------------------------------------- estado",a)
code='#include <cstdio>\n#include <cstring>\n#include <cassert>\nunsigned long timeGetTime(){return 0;}\n'+s[a:b]+'''
int main(){
 remove("game:\\\\controller.cfg");
 assert(avp360_option(-1,-1)==0);
 avp360_species(1);assert(!strcmp(avp360_button(42),"Back + X"));assert(!strcmp(avp360_button(17),"Y"));
 avp360_species(0);assert(!strcmp(avp360_button(27),"Back + X"));
 avp360_species(1); avp360_set_option(1,-1,1);assert(avp360_option(1,0)==8);assert(!strcmp(avp360_button(17),"X"));
 avp360_set_option(1,0,27);assert(avp360_option(1,-1)==2);
 avp360_set_option(-1,-1,2);optLoaded=0;
 assert(avp360_option(-1,-1)==2&&avp360_option(1,0)==27);assert(!strcmp(avp360_button(17),"X"));
 avp360_set_option(1,99,17);assert(avp360_option(1,0)==27);
 remove("game:\\\\controller.cfg");
 puts("PASS controller defaults, species, preset, custom, persistence, bounds");
}
'''
Path("/tmp/options15.cpp").write_text(code)
subprocess.run(["g++","-fsanitize=address,undefined","-O1","/tmp/options15.cpp","-o","/tmp/options15"],check=True)
subprocess.run(["/tmp/options15"],cwd="/tmp",check=True)
