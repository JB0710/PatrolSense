#include "../PatrolSense/detector.h"
#include "../PatrolSense/battery.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
using namespace ps;
static int fails=0,n=0;
#define CHECK(x) do{n++; if(!(x)){fails++;printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);}}while(0)
int main(){
  const uint8_t ax[6]={0,0x25,0xDF,1,2,3}, rnd[6]={0x5A,1,2,3,4,5}, rt[6]={0,0x30,0x44,9,9,9}, zep[6]={0x48,0x46,0x8D,1,1,1}, pv[6]={0x9C,0x83,0xBF,1,1,1};
  const uint8_t l3[6]={0,0x50,0xC2,0x6D,0xC1,0x23}, notl3[6]={0,0x50,0xC2,0x6D,0xD1,0x23};
  CHECK(matchMac(ax).vendor==Vendor::Axon); CHECK(!matchMac(rnd)); CHECK(matchMac(l3).vendor==Vendor::MobileVision); CHECK(!matchMac(notl3));
  const uint8_t cid[]={2,1,6,5,0xFF,0x4D,0x03,1,2}; CHECK(matchBle(rnd,cid,sizeof cid).conf==60);
  const uint8_t both[]={5,0xFF,0x4D,0x03,1,2,3,3,0x81,0xFC}; CHECK(matchBle(rnd,both,sizeof both).conf==80);
  const uint8_t apple[]={2,1,6,5,0xFF,0x4C,0x00,1,2}; CHECK(!matchBle(rnd,apple,sizeof apple));
  const uint8_t sd[]={5,0x16,0x0F,0x18,0x81,0xFC}; CHECK(!matchBle(rnd,sd,sizeof sd)); // UUID bytes inside service data are not a UUID
  const uint8_t trunc[]={30,0xFF,0x4D,0x03}; CHECK(!matchBle(rnd,trunc,sizeof trunc));
  uint8_t bwc[14]={12,0xFF,1,2}; memcpy(bwc+4,"BWCDEVICE",9); CHECK(matchBle(rnd,bwc,13).conf==90);
  CHECK(matchSsid("AB3-X60A",8)); CHECK(!matchSsid("AB5-X",5)); CHECK(!matchSsid("ABC",3)); CHECK(matchSsid("AXON-1",6)); CHECK(!matchSsid("Axon12-5g",9));
  uint8_t fr[64]={0x80}; memcpy(fr+10,rnd,6); fr[36]=0; fr[37]=6; memcpy(fr+38,"AB4-99",6); uint8_t mac[6];
  CHECK(matchWifi(fr,64,true,mac).vendor==Vendor::Axon); CHECK(!memcmp(mac,rnd,6)); CHECK(!matchWifi(fr,40,true,mac)); CHECK(!matchWifi(fr,10,true,mac)); CHECK(!matchWifi(fr,64,false,mac));
  // random bytes must never crash or read out of bounds (run under ASan)
  srand(1); for(int i=0;i<300000;i++){ size_t l=rand()%64; uint8_t*b=(uint8_t*)malloc(l+1); for(size_t k=0;k<l;k++)b[k]=rand(); matchBle(rnd,b,l); matchWifi(b,l,true,mac); free(b);}  
  Config c; CHECK(adjustedConf(matchMac(pv),c)==40); CHECK(adjustedConf(matchMac(zep),c)<alertThreshold(c)); c.region=Region::AllUS; CHECK(adjustedConf(matchMac(zep),c)==75);
  { Detector d; Match m=matchMac(ax); uint32_t t=1000;
    CHECK(d.evaluate(t).state==State::Clear);
    d.observe(ax,m,-88,t); CHECK(d.evaluate(t).state==State::Detected);
    State prev=State::Detected; int flips=0;
    for(int r=-88;r<=-50;r+=2){t+=300;d.observe(ax,m,r,t);State s=d.evaluate(t).state; if(s!=prev){flips++;prev=s;}} CHECK(prev==State::Close); CHECK(flips==1);
    for(int i=0;i<40;i++){t+=300;d.observe(ax,m,i%2?-63:-68,t);State s=d.evaluate(t).state;if(s!=prev){flips++;prev=s;}} CHECK(flips==1);
    CHECK(d.evaluate(t+6000).state==State::Detected); CHECK(d.evaluate(t+13000).state==State::Clear); }
  { Detector d; Match m=matchMac(rt); d.observe(rt,m,-50,1); d.observe(rt,m,-50,2); Status s=d.evaluate(3); CHECK(s.state==State::Clear&&s.possible==Vendor::Router); d.cfg.routerAlerts=true; CHECK(d.evaluate(4).state==State::Close); }
  { Detector d; Match m; m.vendor=Vendor::Axon; m.conf=60; d.cfg.region=Region::AllUS; d.observe(rnd,m,-80,1); CHECK(d.evaluate(2).state==State::Clear); d.observe(rnd,m,-80,3); CHECK(d.evaluate(4).state==State::Detected);
    d.ignore(rnd); CHECK(d.evaluate(5).state==State::Clear); d.observe(rnd,m,-50,6); CHECK(d.evaluate(7).state==State::Clear); d.clearIgnores(); d.observe(rnd,m,-50,8); d.observe(rnd,m,-50,9); CHECK(d.evaluate(9).state==State::Close); }
  { Detector d; Match m=matchMac(ax); for(int i=0;i<200;i++){uint8_t a[6]={0,0x25,0xDF,0,0,(uint8_t)i}; d.observe(a,m,-70,100+i);} CHECK(d.evaluate(300).hasBest); }
  { Detector d; Match m=matchMac(ax); d.observe(ax,m,-60,0xFFFFFF00u); d.observe(ax,m,-60,0xFFFFFF80u); CHECK(d.evaluate(0x80).state==State::Close);} // millis rollover
  CHECK(beepInterval(State::Clear,50)==0); CHECK(beepInterval(State::Detected,10)>beepInterval(State::Detected,60)); CHECK(beepInterval(State::Detected,100)>beepInterval(State::Close,60));
  // Flock
  const uint8_t fl[6]={0xB4,0x1E,0x52,1,2,3}; CHECK(matchMac(fl).vendor==Vendor::Flock);
  CHECK(matchSsid("Flock-A1B2C3",12).conf==88); CHECK(matchSsid("FLOCK-1",7)); CHECK(!matchSsid("Flocking",8)); CHECK(!matchSsid("Floc",4));
  auto nm=[&](const char*x,bool cid){uint8_t a[40];size_t l=strlen(x);a[0]=l+1;a[1]=9;memcpy(a+2,x,l);size_t e=l+2;if(cid){a[e]=3;a[e+1]=0xFF;a[e+2]=0xC8;a[e+3]=9;e+=4;}return matchBle(rnd,a,e);};
  CHECK(nm("FS Ext Battery",0).conf==80); CHECK(nm("Penguin-0123456789",0).conf==70); CHECK(nm("Penguin-0123456789",1).conf==80); CHECK(nm("FS-9A3F10",0).conf==70);
  CHECK(!nm("FS-Speaker",0)); CHECK(!nm("Penguin-Lamp",0)); CHECK(!nm("0123456789",0)); CHECK(nm("Lamp",1).conf==40); CHECK(nm("Flock X",0).conf==55);
  uint8_t rv[18]={17,7,0xFB,0x34,0x9B,0x5F,0x80,0,0,0x80,0,0x10,0,0,0x00,0x31,0,0}; CHECK(matchBle(rnd,rv,18).vendor==Vendor::FlockAudio); rv[15]=0x18; CHECK(!matchBle(rnd,rv,18));
  { Detector d; d.observe(fl,matchMac(fl),-50,1); d.observe(fl,matchMac(fl),-50,2); Status s=d.evaluate(3); CHECK(s.state==State::Clear&&s.hasCamera&&!s.hasBest); // a camera never raises a police alert
    Blip b[4]; CHECK(d.blips(b,4,3)==1&&b[0].kind==BlipKind::Camera&&b[0].angle<360);
    d.observe(ax,matchMac(ax),-50,4); d.observe(ax,matchMac(ax),-50,5); s=d.evaluate(6); CHECK(s.state==State::Close&&s.hasCamera); CHECK(d.blips(b,1,6)==1);
    d.cfg.flockAlerts=false; s=d.evaluate(7); CHECK(!s.hasCamera&&s.state==State::Close&&s.possible==Vendor::None); d.cfg.flockAlerts=true; d.ignore(fl); CHECK(!d.evaluate(8).hasCamera); CHECK(d.evaluate(20000).state==State::Clear); CHECK(d.blips(b,4,20000)==0); }
  for(int l=1;l<=100;l++){CHECK(ledPower(l)>=ledPower(l-1));CHECK(ledInterval(l)<=ledInterval(l-1));} CHECK(ledPower(100)==100&&ledPower(0)==8&&ledInterval(100)>=170&&ledInterval(255)>=170);
  { uint8_t p=9; CHECK(batteryFromGauge(0x0F,p)&&p==100); CHECK(batteryFromGauge(0xE0,p)&&p==25); CHECK(batteryFromGauge(0xF0,p)&&p==0); CHECK(!batteryFromGauge(0x50,p));
    CHECK(!batteryFromMillivolts(1300,p)); CHECK(!batteryFromMillivolts(0,p)); CHECK(!batteryFromMillivolts(5000,p)); CHECK(batteryFromMillivolts(3790,p)&&p==50); CHECK(batteryFromMillivolts(4250,p)&&p==100); CHECK(batteryFromMillivolts(3000,p)&&p==0);
    int last=0; for(int v=2800;v<=4400;v+=5){CHECK(batteryFromMillivolts(v,p)&&p>=last&&p<=100); last=p;} }
  { Detector d; Match m=matchMac(ax); Track o[3]; for(int i=0;i<12;i++) d.observe(ax,m,-90+3*i,100+i); CHECK(d.list(o,3,120)==1&&trendOf(o[0])==Trend::Closing);
    for(int i=0;i<12;i++) d.observe(ax,m,-57-3*i,200+i); d.list(o,3,220); CHECK(trendOf(o[0])==Trend::Leaving); for(int i=0;i<90;i++) d.observe(ax,m,-80,300+i); d.list(o,3,400); CHECK(trendOf(o[0])==Trend::Steady);
    for(int i=0;i<6;i++){uint8_t a[6]={0,0x25,0xDF,9,9,(uint8_t)i}; d.observe(a,m,-60-(i*7)%11,400);} CHECK(d.list(o,3,401)==3&&o[0].rssi>=o[1].rssi&&o[1].rssi>=o[2].rssi&&o[0].rssi==-60); CHECK(d.list(o,3,90000)==0);
    int a,b,pa=0,pb=0; for(int r=-30;r>=-110;r--){distanceBand(r,a,b); CHECK(a<b&&a>=pa&&b>=pb&&a>=5&&b<=1000); pa=a;pb=b;} }
  { // Axon Signal: service data FE6C with 24 bytes, for up to about 30 seconds
    uint8_t a[31]={2,1,6,27,0x16,0x6C,0xFE}; for(int i=7;i<31;i++) a[i]=i; Match m=matchBle(rnd,a,31); CHECK(m.vendor==Vendor::Axon&&m.conf==80&&m.signal);
    CHECK(!matchBle(rnd,cid,sizeof cid).signal); a[3]=26; CHECK(!matchBle(rnd,a,30).signal); a[3]=27; a[5]=0x6B; CHECK(!matchBle(rnd,a,31).signal); a[5]=0x6C; memcpy(a+9,"BWCDEVICE",9); CHECK(!matchBle(rnd,a,31).signal&&matchBle(rnd,a,31).conf==90);
    Detector d; d.observe(rnd,m,-80,1000); Status s=d.evaluate(1001); CHECK(s.state==State::Detected&&s.best.signal&&!strcmp(trackName(s.best),"Axon Signal"));
    d.observe(ax,matchMac(ax),-50,1002); d.observe(ax,matchMac(ax),-50,1003); s=d.evaluate(1004); CHECK(s.best.signal&&s.state==State::Close); // outranks a stronger camera
    Track o[4]; CHECK(d.list(o,4,1004)==2&&!o[0].signal&&o[1].signal);
    CHECK(!d.evaluate(1000+8500).best.signal);
    d.reset(); uint32_t t=5000; for(;t<=35000;t+=500){d.observe(rnd,m,-80,t); CHECK(d.evaluate(t).best.signal);} for(;t<=60000;t+=500) d.observe(rnd,m,-80,t); CHECK(!d.evaluate(t).best.signal&&d.evaluate(t).state==State::Detected);
    Match plain=matchMac(ax); for(;t<=90000;t+=500) d.observe(rnd,plain,-80,t); d.observe(rnd,m,-80,t); CHECK(d.evaluate(t).best.signal); }
  { // Drone Remote ID (ASTM F3411) over BLE: service data UUID 0xFFFA + ODID app code 0x0D
    uint8_t ble[]={2,1,6, 6,0x16,0xFA,0xFF,0x0D,0x00,0x11,0x22}; Match m=matchBle(rnd,ble,sizeof ble);
    CHECK(m.vendor==Vendor::Drone&&m.conf==90);
    ble[5]=0xF9; CHECK(!matchBle(rnd,ble,sizeof ble)); ble[5]=0xFA; ble[7]=0x0C; CHECK(!matchBle(rnd,ble,sizeof ble)); // wrong UUID / app code
    uint8_t mac[6];
    uint8_t bc[60]; memset(bc,0,sizeof bc); bc[0]=0x80; for(int i=0;i<6;i++) bc[10+i]=0xAB; // beacon + transmitter addr
    int o=38; bc[o]=0xDD;bc[o+1]=5;bc[o+2]=0xFA;bc[o+3]=0x0B;bc[o+4]=0xBC;bc[o+5]=0x0D;bc[o+6]=0; // vendor IE, OUI FA:0B:BC type 0x0D
    CHECK(matchWifi(bc,o+7,true,mac).vendor==Vendor::Drone); CHECK(!memcmp(mac,bc+10,6));
    bc[o+4]=0xBD; CHECK(!matchWifi(bc,o+7,true,mac)); bc[o+4]=0xBC; // wrong OUI, then restore
    uint8_t act[48]; memset(act,0,sizeof act); act[0]=0xD0; act[30]=0xFA;act[31]=0x0B;act[32]=0xBC;act[33]=0x0D; // NaN action frame
    CHECK(matchWifi(act,48,true,mac).vendor==Vendor::Drone);
    Detector d; Match w=matchWifi(bc,o+7,true,mac); d.observe(mac,w,-70,1); Status s=d.evaluate(2);
    CHECK(s.state==State::Detected&&s.hasBest&&!strcmp(trackName(s.best),"Drone Detected")); // conf 90 alerts on first hit
    Blip bl[2]; CHECK(d.blips(bl,2,2)==1&&bl[0].kind==BlipKind::Drone&&bl[0].icon==BlipIcon::Drone); }
  { // --- RFSentinel / Argus DB signature additions ---
    const uint8_t gl1[]={3,0xFF,0x53,0x0D}; CHECK(matchBle(rnd,gl1,sizeof gl1).vendor==Vendor::Glasses && matchBle(rnd,gl1,sizeof gl1).conf==70); // Ray-Ban/Luxottica company ID
    const uint8_t gl2[]={3,0xFF,0xC2,0x03}; CHECK(matchBle(rnd,gl2,sizeof gl2).vendor==Vendor::Glasses);                  // Snap
    const uint8_t gl3[]={3,0x03,0x45,0xFE}; CHECK(matchBle(rnd,gl3,sizeof gl3).vendor==Vendor::Glasses);                  // service UUID 0xFE45
    const uint8_t mo1[]={3,0xFF,0xEC,0x04}; CHECK(matchBle(rnd,mo1,sizeof mo1).vendor==Vendor::Motorola && matchBle(rnd,mo1,sizeof mo1).conf==75); // Moto company ID (radio: alerts strongly)
    { const uint8_t mm[6]={0x4C,0xCC,0x34,1,2,3}; Detector dm; Match mmm=matchMac(mm); dm.observe(mm,mmm,-70,1000); dm.observe(mm,mmm,-70,1300); CHECK(dm.evaluate(1300).state==State::Detected); } // Motorola now alerts
    const uint8_t mo2[]={3,0x03,0x8E,0xFD}; CHECK(matchBle(rnd,mo2,sizeof mo2).vendor==Vendor::Motorola);                 // Moto UUID 0xFD8E
    const uint8_t mp[]={17,0x06,0x8F,0x95,0xC0,0x2A,0x87,0x0A,0xF7,0x95,0x52,0x46,0x94,0x83,0x58,0xAE,0x20,0x23}; CHECK(matchBle(rnd,mp,sizeof mp).vendor==Vendor::Motorola); // PTT 128-bit
    const uint8_t fb[]={17,0x06,0x6F,0x2E,0x17,0xDF,0x14,0x18,0xE5,0x9F,0xA8,0x46,0x32,0x95,0x38,0xBB,0xCC,0xE8}; CHECK(matchBle(rnd,fb,sizeof fb).vendor==Vendor::Flock && matchBle(rnd,fb,sizeof fb).conf==80); // Flock battery UUID
    uint8_t g30[18]={17,7,0xFB,0x34,0x9B,0x5F,0x80,0,0,0x80,0,0x10,0,0,0x00,0x30,0,0}; CHECK(matchBle(rnd,g30,18).vendor==Vendor::FlockAudio); // Flock gunshot 0x3000
    const uint8_t gs[6]={0xD4,0x11,0xD6,1,2,3}; CHECK(matchMac(gs).vendor==Vendor::Gunshot);                              // ShotSpotter
    const uint8_t al[6]={0x0C,0xBF,0x15,1,2,3}; CHECK(matchMac(al).vendor==Vendor::Alpr && matchMac(al).conf==70);        // Genetec ALPR
    const uint8_t al2[6]={0x00,0x17,0x3D,1,2,3}; CHECK(matchMac(al2).vendor==Vendor::Alpr);                              // Neology
    const uint8_t fn[6]={0x14,0x5A,0xFC,1,2,3}; CHECK(matchMac(fn).vendor==Vendor::Flock);                               // new Flock OUI
    const uint8_t fco[6]={0x70,0xC9,0x4E,1,2,3}; CHECK(matchMac(fco).vendor==Vendor::Flock);                             // community Flock OUI
    const uint8_t fmb[6]={0xE4,0xAA,0xEA,0x80,1,2}; CHECK(matchMac(fmb).vendor==Vendor::Flock && matchMac(fmb).conf==70); // Flock MAC block
    const uint8_t fmb2[6]={0xE4,0xAA,0xEA,0x90,1,2}; CHECK(!matchMac(fmb2));                                             // wrong 4th byte
    const uint8_t kw[6]={0xE0,0xDA,0xDC,1,2,3}; CHECK(matchMac(kw).vendor==Vendor::Radio);                               // Kenwood
    const uint8_t mo3[6]={0x00,0x24,0x37,1,2,3}; CHECK(matchMac(mo3).vendor==Vendor::Motorola);                          // new Moto OUI
    const uint8_t dj[6]={0x88,0x29,0x85,1,2,3}; CHECK(matchMac(dj).vendor==Vendor::Drone);                               // DJI
    const uint8_t pa[6]={0x00,0x26,0x7E,1,2,3}; CHECK(matchMac(pa).vendor==Vendor::Drone);                               // Parrot
    CHECK(!strcmp(vendorName(Vendor::Glasses),"Recording Glasses")); CHECK(!strcmp(vendorName(Vendor::Gunshot),"Gunshot Sensor"));
    CHECK(!strcmp(vendorName(Vendor::Alpr),"ALPR Camera Detected")); CHECK(!strcmp(vendorName(Vendor::Radio),"Police Radio")); }
  printf("%d checks, %d failed\n",n,fails); return fails!=0; }
