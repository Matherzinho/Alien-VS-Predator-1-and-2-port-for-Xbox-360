from pathlib import Path
import subprocess
s=Path('platform/xbox360/avp2/xbox/mss_xbox.cpp').read_text()
a=s.index('static inline U32 stream_end(');b=s.index('static void stream_seek(',a)
prefix='''#include <cstdint>
#include <cmath>
#include <cassert>
#include <cstdio>
using U32=uint32_t; using U8=uint8_t; using S16=int16_t;
enum { OBJ_STREAM=3,SMP_PLAYING=4,MAX_OBJECTS=256,RING_FRAMES=65536 };
struct Guard {};
struct XStream { U32 base,frames,frameBytes,rd,wr; bool seek,mute; U8 *ring; };
struct XObj { int kind; XStream *stream; U32 status; bool paused; double pos; int loops,bits,channels; U32 rate; };
static XObj g_Obj[MAX_OBJECTS];
static uint16_t le16(const U8 *p){return p[0]|(p[1]<<8);}
'''
tests='''
int main(){
 U8 ring[RING_FRAMES*4]={}; XStream stream={0,100000,4,0,1000,false,false,ring};
 XObj &o=g_Obj[0];o={OBJ_STREAM,&stream,SMP_PLAYING,false,0,1,16,2,1000};
 for(unsigned i=0;i<1000;++i){ring[i*4+1]=0x40;ring[i*4+3]=0xc0;}
 assert(fabs(avp360_stream_amplitude(&o)-0.5f)<0.0001f);
 assert(avp360_stream_amplitude(nullptr)==0);
 o.pos=1000;assert(avp360_stream_amplitude(&o)==0);
 o.pos=0;stream.seek=true;assert(avp360_stream_amplitude(&o)==0);stream.seek=false;
 o.paused=true;assert(avp360_stream_amplitude(&o)==0);o.paused=false;
 stream.rd=1;assert(avp360_stream_amplitude(&o)==0);stream.rd=0;
 o.bits=8;o.channels=1;stream.frameBytes=1;o.pos=65530;stream.rd=65530;stream.wr=65545;
 for(unsigned i=0;i<RING_FRAMES;++i)ring[i]=192;
 assert(fabs(avp360_stream_amplitude(&o)-0.5f)<0.0001f);
 stream.frames=65535;stream.wr=65535;assert(fabs(avp360_stream_amplitude(&o)-0.5f)<0.0001f);
 o.pos=65535;assert(avp360_stream_amplitude(&o)==0);
 puts("PASS stream jaw: PCM16 stereo, PCM8 mono, ring wrap, publication bounds, seek, pause, EOF");
}
'''
Path('/tmp/streamjaw20.cpp').write_text(prefix+s[a:b]+tests)
subprocess.run(['g++','-fsanitize=address,undefined','-g','/tmp/streamjaw20.cpp','-o','/tmp/streamjaw20'],check=True)
subprocess.run(['/tmp/streamjaw20'],check=True)
