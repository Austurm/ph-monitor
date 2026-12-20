"""Host tests of functions taken directly from the sketch, using file and clock doubles."""
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

source=Path('firmware/ph_monitor/ph_monitor.ino').read_text(encoding='utf8')


def section(start,end):
    a=source.index(start)
    return source[a:source.index(end,a)]


code=r'''
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
#include <stdlib.h>

struct String{
 const char*s;
 bool operator!=(String a){return strcmp(s,a.s);}
 bool operator==(const char*a){return !strcmp(s,a);}
 bool operator!=(const char*a){return strcmp(s,a);}
};
uint32_t clockms=0;
uint32_t millis(){return clockms;}
uint32_t nowUnix(){return 1700000000+clockms/1000;}
uint32_t uptimeSeconds(){return clockms/1000;}
bool stableSample(){return true;}
String captureToken(){return {"ok"};}
struct Fake{
 bool fail=false;
 unsigned char buf[64];
 size_t putBytes(const char*,void* src,size_t n){if(fail)return 0;memcpy(buf,src,n);return n;}
 size_t getBytes(const char*,void* dst,size_t n){memcpy(dst,buf,n);return n;}
}prefs;
uint32_t esp_crc32_le(uint32_t crc,const uint8_t *b,size_t n){
 crc=~crc;
 while(n--){crc^=*b++;for(int i=0;i<8;i++)crc=(crc>>1)^((crc&1)?0xedb88320:0);}
 return ~crc;
}
struct File{
 FILE*f;
 operator bool(){return f!=nullptr;}
 size_t size(){long p=ftell(f);fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,p,SEEK_SET);return n;}
 size_t read(uint8_t*b,size_t n){return fread(b,1,n,f);}
 ~File(){if(f)fclose(f);}
};
struct FS{File open(const char*path,const char*){return {fopen(path,"rb")};}}LittleFS;
const int HIST=1440;
'''
code+=section('enum Quality','WebServer server')
code+=section('float draftMid','void observeVoltage')
code+=section('void clearDraft','bool authorizeEdit')
code+=section('float rawPh','// Reads the DS18B20')
code+=section('static_assert(sizeof(Rec)','// Never infer')
code+=section('void pushHist','bool saveAllHistory')
code+=section('void recordSample','// ---------- Web handlers')
code+=section('bool validCal','void loadCal')
code+=section('bool changeCal','void handleCal')
code+=r'''
bool take(const char*k,float v,float t){curV=v;curT=t;curPh=toPh(v);return changeCal({k},{"ok"});}
int main(){
 preferencesOK=true;
 assert(!changeCal({"reset"},{"old"}));
 assert(!take("v686",2.5,NAN));
 assert(take("v686",2.5,25));
 assert(!take("v400",3.05,10));
 assert(take("v400",3.05,25));
 assert(!take("v918",2.05,NAN));
 assert(!take("v918",3.2,25));
 prefs.fail=true;assert(!take("v918",2.05,25));assert(!captured);
 prefs.fail=false;assert(take("v918",2.05,25));
 assert(fabs(toPh(3.05)-4.01)<.0001&&fabs(toPh(2.5)-6.86)<.0001&&fabs(toPh(2.05)-9.18)<.0001);
 curT=15;assert(fabs(toPh(2.05)-9.255655)<.0001);
 curT=-127;assert(!atcActive());
 recordSample();assert(measurement.flags&UNCHECKED);
 assert(!take("verify",2.5,25));
 assert(!take("acidCheck",2.5,25));
 assert(!take("acidCheck",2.05,25));
 clockms=20000;assert(take("acidCheck",3.05,25));
 assert(take("verify",2.5,25));recordSample();assert(measurement.flags==ATC_ON);
 assert(take("pause",2.5,25));assert(!checkedAt);
 assert(take("v686",2.5,25));clearDraft();assert(!take("v400",3.05,25));
 assert(take("v686",2.5,25));clockms+=1800001;assert(!take("v400",3.05,25));
 assert(take("v686",2.5,25));assert(take("v400",2.05,25));
 assert(take("v918",3.05,25));assert(!take("acidCheck",3.05,25));recordSample();assert(measurement.flags&UNCHECKED);
 puts("PASS calibration, missing temperature, interrupted draft, expiry, write failure, reversed set stays unchecked");
 hist=(Rec*)calloc(HIST,sizeof(Rec));assert(hist);
 FILE*f=fopen("records","wb");
 for(unsigned i=0;i<4;i++){
   Rec r=measurement;r.seq=i;r.crc=crcOf(r);if(i==1)r.ph=8;
   fwrite(&r,1,i==3?7:sizeof r,f);
 }
 fclose(f);
 assert(loadFile("records",false));assert(histCount==2&&lostRecords==2&&hist[1].seq==2);
 histHead=histCount=lostRecords=0;
 f=fopen("legacy","wb");
 for(unsigned i=0;i<4;i++){
   Rec r=measurement;if(i==1)r.v=NAN;
   fwrite(&r,1,i==3?5:16,f);
 }
 fclose(f);
 assert(loadFile("legacy",true));assert(histCount==2&&lostRecords==2&&hist[1].flags==LEGACY);
 for(int i=0;i<4320;i++)pushHist(measurement);
 assert(histCount==HIST&&rolling);
 free(hist);
 puts("PASS legacy and current history corruption, valid suffix, partial tails and ring wrap");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp,'test.cpp').write_text(code,encoding='utf8')
    compiler=[os.environ['ZIG'],'cc','-nostdlib++','-fno-exceptions'] if 'ZIG' in os.environ else [shutil.which('c++') or 'g++']
    exe=Path(tmp,'test.exe' if os.name=='nt' else 'test')
    subprocess.run([*compiler,'-std=c++17','test.cpp','-o',str(exe)],cwd=tmp,check=True)
    subprocess.run([str(exe)],cwd=tmp,check=True)
