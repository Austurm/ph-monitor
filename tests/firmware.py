"""Host tests of functions taken directly from the sketch, using file, probe and clock doubles."""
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
#include <errno.h>
#include <sys/stat.h>

#define HEX 16
// Stand-ins for <algorithm>, because the ZIG build below has no C++ library.
size_t min(size_t a,size_t b){return a<b?a:b;}
struct Range{float*first,*second;};
Range minmax_element(float*a,float*b){
 Range r{a,a};
 for(;a<b;++a){if(*a<*r.first)r.first=a;if(*a>*r.second)r.second=a;}
 return r;
}
struct String{
 char s[40];
 String(const char*a=""){snprintf(s,sizeof s,"%s",a);}
 String(uint32_t n,int base=10){snprintf(s,sizeof s,base==HEX?"%x":"%u",(unsigned)n);}
 bool operator==(const String&b)const{return !strcmp(s,b.s);}
 bool operator!=(const String&b)const{return strcmp(s,b.s);}
 void operator+=(const String&b){size_t n=strlen(s);snprintf(s+n,sizeof s-n,"%s",b.s);}
 String operator+(const String&b)const{String r=*this;r+=b;return r;}
 int indexOf(char c)const{const char*p=strchr(s,c);return p?int(p-s):-1;}
 String substring(int a)const{return String(s+a);}
 const char*c_str()const{return s;}
};
uint32_t clockms=0;
uint32_t millis(){return clockms;}
uint32_t nowUnix(){return 1700000000+clockms/1000;}
uint32_t uptimeSeconds(){return clockms/1000;}
struct Fake{
 bool fail=false;
 unsigned char buf[64];
 size_t putBytes(const char*,void* src,size_t n){if(fail)return 0;memcpy(buf,src,n);return n;}
 size_t putInt(const char*,int){return fail?0:4;}
 size_t getBytes(const char*,void* dst,size_t n){memcpy(dst,buf,n);return n;}
}prefs;
uint32_t esp_crc32_le(uint32_t crc,const uint8_t *b,size_t n){
 crc=~crc;
 while(n--){crc^=*b++;for(int i=0;i<8;i++)crc=(crc>>1)^((crc&1)?0xedb88320:0);}
 return ~crc;
}
struct File{
 FILE*f;
 ~File(){close();}
 operator bool(){return f!=nullptr;}
 void close(){if(f)fclose(f);f=nullptr;}
 size_t size(){long p=ftell(f);fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,p,SEEK_SET);return n;}
 size_t read(uint8_t*b,size_t n){return fread(b,1,n,f);}
 size_t write(const uint8_t*b,size_t n){return fwrite(b,1,n,f);}
 bool seek(size_t p){return !fseek(f,p,SEEK_SET);}
};
struct FS{ // the board's root folder is the working folder of the test
 static const char*host(const String&p){return p.s+(p.s[0]=='/');}
 File open(const String&p,const char*mode){return {fopen(host(p),*mode=='w'?"wb":"rb")};}
 bool exists(const String&p){return open(p,"r");}
 bool rename(const String&a,const String&b){remove(host(b));return !::rename(host(a),host(b));}
 int formats=0;
 bool format(){++formats;return true;}
 bool begin(bool){return true;}
}LittleFS;
struct Server{
 String format;int code=0;
 String arg(const char*){return format;}
 void send(int c,const char*,const char*){code=c;}
}server;
bool authorizeEdit(){return true;}
struct Probe{ // like DallasTemperature, only begin() looks for probes
 bool plugged=false;int found=0;
 void begin(){found=plugged;}
 int getDeviceCount(){return found;}
 float getTempCByIndex(int){return plugged&&found?25:-127;}
 void requestTemperatures(){}
}tempSensor;
const int HIST=1440;
'''
code+=section('enum Quality','WebServer server')
code+=section('float draftMid','bool authorizeEdit')
code+=section('float rawPh','// Reads the DS18B20')
code+=section('float readTemp','constexpr uint32_t MIN_EPOCH')
code+=section('static_assert(sizeof(Rec)','// Never infer')
code+=section('void pushHist','void resolveTime').replace('"/littlefs%s"','".%s"')
code+=section('void recordSample','// ---------- Web handlers')
code+=section('bool validCal','void loadCal')
code+=section('bool changeCal','void handleCal')
code+=section('void handleClear','// ---------- Setup / loop')
code+=r'''
// Samples every 2 s in one solution. The slight noise keeps the signal from looking flat.
void dip(float v,float t,int samples=30){
 while(samples--){clockms+=2000;++sampleId;curV=v+(samples&1)*.001f;curT=t;curPh=toPh(curV);observeVoltage();}
}
bool take(const char*k,float v,float t){dip(v,t);return changeCal(k,captureToken());}
int main(){
 preferencesOK=true;
 assert(!changeCal("reset","old"));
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
  // Compensation: bad values, a stale token and an open calibration are refused.
 const uint32_t before=calRevision;
 const char*bad[]={"comp","compx","comp1x","comp21","comp-21"};
 for(const char*k:bad)assert(!changeCal(k,captureToken()));
 assert(!changeCal("comp5","1:1"));
 assert(changeCal("comp-5",captureToken())&&vcomp==-5&&calRevision==before-5&&!checkedAt);
 prefs.fail=true;assert(!changeCal("comp3",captureToken())&&vcomp==-5);prefs.fail=false;
 assert(changeCal("comp0",captureToken())&&calRevision==before);
 assert(take("v686",2.5,25)&&!changeCal("comp1",captureToken())&&isfinite(draftMid));clearDraft();
 curT=-127;assert(!atcActive());
 recordSample();assert(measurement.flags&UNCHECKED);
 assert(!take("verify",2.5,25));
 assert(!take("acidCheck",2.5,25));
 assert(!take("acidCheck",2.05,25));
 assert(take("acidCheck",3.05,25));
 assert(take("verify",2.5,25));dip(2.5,25);recordSample();assert(measurement.flags==ATC_ON);
 for(int i=0;i<4;i++){curT=NAN;recordSample();}
 assert(checkedAt&&measurement.flags&TEMP_FAULT);
 curT=25;recordSample();
 for(int i=0;i<4;i++){curT=NAN;recordSample();}
 assert(checkedAt);recordSample();assert(!checkedAt);
 assert(take("acidCheck",3.05,25));assert(take("verify",2.5,25));
 assert(take("pause",2.5,25));assert(!checkedAt);
 assert(take("v686",2.5,25));clearDraft();assert(!take("v400",3.05,25));
 assert(take("v686",2.5,25));clockms+=1800001;assert(!take("v400",3.05,25));
 assert(take("v686",2.5,25));assert(take("v400",2.05,25));
 assert(take("v918",3.05,25));assert(!take("acidCheck",3.05,25));recordSample();assert(measurement.flags&UNCHECKED);
 puts("PASS calibration, missing temperature, interrupted draft, expiry, write failure, reversed set stays unchecked");
 String seen=captureToken();sampleId+=5;assert(recentToken(seen));
 ++sampleId;assert(!recentToken(seen));
 seen=captureToken();++revision;assert(!recentToken(seen));
 assert(!recentToken(String(sampleId+3)+":"+String(revision)));assert(!recentToken(":")&&!recentToken("ok"));
 float off=.2f; // volts still to go for a probe that needs two minutes to settle
 windowCount=0;
 do{off*=.951f;dip(2.5f+off,25,1);}while(!stableSample());
 assert(off>.05f&&!settledSample());
 while(!settledSample()){off*=.951f;dip(2.5f+off,25,1);}
 assert(off<.006f);
 readTemp();tempSensor.plugged=true;
 clockms+=2000;readTemp();clockms+=2000;assert(readTemp()==25);
 puts("PASS old and fake tokens, slow probe, probe plugged in late");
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
 puts("PASS legacy and current history corruption, valid suffix, partial tails and ring wrap");
 // Power cut during the first start after v1.5: the old file is complete, its copy is not.
 Rec r=measurement;r.crc=crcOf(r);
 f=fopen("hist.bin","wb");for(int i=0;i<100;i++)fwrite(&r,1,16,f);
 fclose(f);
 f=fopen("next16","wb");fwrite(&r,1,sizeof r,f);
 fclose(f);
 for(int start=0;start<2;start++){
   histHead=histCount=lostRecords=0;historyMounted=true;
   assert(loadHistory()&&histCount==100&&!lostRecords&&!recovery);
   assert(LittleFS.exists("/hist.bin")&&LittleFS.exists(HIST_FILE)&&!LittleFS.exists("/next16"));
 }
 puts("PASS power cut during the upgrade from v1.5");
 // Storage is erased only when it does not work and the operator asks for it.
 historyOK=true;server.format="1";handleClear();
 assert(server.code==200&&!histCount&&!LittleFS.formats);
 historyMounted=historyOK=false;server.format="";handleClear();
 assert(server.code==503&&!LittleFS.formats);
 server.format="1";handleClear();
 assert(server.code==200&&historyOK&&LittleFS.formats==1);
 free(hist);
 puts("PASS clear and storage repair");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp,'test.cpp').write_text(code.replace('std::',''),encoding='utf8')
    compiler=[os.environ['ZIG'],'cc','-nostdlib++','-fno-exceptions'] if 'ZIG' in os.environ else [shutil.which('c++') or 'g++']
    exe=Path(tmp,'test.exe' if os.name=='nt' else 'test')
    subprocess.run([*compiler,'-std=c++17','test.cpp','-o',str(exe)],cwd=tmp,check=True)
    subprocess.run([str(exe)],cwd=tmp,check=True)
