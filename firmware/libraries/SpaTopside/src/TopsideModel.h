#pragma once
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "TopsideConfig.h"
namespace topside {
enum class Key:uint8_t {Jets=0,Light=1,Up=2,Down=3,None=4};
enum class Gesture:uint8_t {Short,Long,Repeat};
struct Event {Key key=Key::None;Gesture gesture=Gesture::Short;};
class Buttons {
    uint8_t raw=0,stable=0;uint32_t changed=0,downAt=0,repeatAt=0,releaseAt=0;
    bool armed=false,suppressed=false,longSent=false;
public:
    bool stuck=false;
    Event poll(uint32_t now,uint8_t mask){
        mask&=15;
        if(mask!=raw){raw=mask;changed=now;}
        if(!armed){
            if(raw){releaseAt=now;if(uint32_t(now-changed)>=StuckMs)stuck=true;}
            else if(uint32_t(now-releaseAt)>=100){armed=true;suppressed=false;stuck=false;}
            return {};
        }
        if(raw&&(raw&(raw-1)))suppressed=true;
        if(uint32_t(now-changed)>=DebounceMs&&stable!=raw){
            uint8_t old=stable;stable=raw;
            if(stable){if(old)suppressed=true;downAt=repeatAt=now;longSent=false;}
            else {
                if(suppressed){armed=false;releaseAt=now;return {};}
                if(old&&!longSent){for(unsigned i=0;i<4;i++)if(old==(1<<i))return {(Key)i,Gesture::Short};}
            }
        }
        if(!stable||raw!=stable||suppressed)return {};
        if(uint32_t(now-downAt)>=StuckMs){stuck=true;suppressed=true;return {};}
        Key key=Key::None;for(unsigned i=0;i<4;i++)if(stable==(1<<i))key=(Key)i;
        if(!longSent&&uint32_t(now-downAt)>=LongPressMs){longSent=true;repeatAt=now;return {key,Gesture::Long};}
        if(longSent&&(key==Key::Up||key==Key::Down)&&uint32_t(now-repeatAt)>=RepeatMs){repeatAt=now;return {key,Gesture::Repeat};}
        return {};
    }
};
// V0.9.3 recovery controls at the tub. Two-button holds plus an on-screen confirmation, so a
// bump or a child cannot trigger them. The controller still applies every safety check.
enum class Recovery:uint8_t {None,AckRestart,ResetFault,ExitService,EmergencyStop};
struct RecoveryCombo {uint8_t mask;uint32_t holdMs;Recovery action;Key confirm;};
// Masks: Jets=1 Light=2 Up=4 Down=8. confirm==Key::None means it acts at the end of the hold.
static constexpr RecoveryCombo RecoveryCombos[]={
    {4|8,3000,Recovery::AckRestart,Key::None},      // Temp up + Temp down, 3 s
    {2|8,5000,Recovery::ResetFault,Key::Light},     // Light + Temp down, 5 s, then Light
    {1|2,5000,Recovery::ExitService,Key::Jets},     // Jets + Light, 5 s, then Jets
    {1,5000,Recovery::EmergencyStop,Key::None},     // Jets alone, 5 s: everything off
};
static constexpr uint32_t RecoveryConfirmMs=10000;
inline const char*recoveryName(Recovery r){
    return r==Recovery::AckRestart?"Acknowledge restart":r==Recovery::ResetFault?"Reset fault":
           r==Recovery::ExitService?"Exit Service Mode":r==Recovery::EmergencyStop?"Emergency stop":"";
}
class RecoveryInput {
    uint8_t held=0;uint32_t heldAt=0;bool fired=false;uint32_t pendingUntil=0;
public:
    Recovery pending=Recovery::None;Key pendingKey=Key::None;
    Recovery holding=Recovery::None;int secondsLeft=0;
    // Call every loop with the raw mask. Returns an action to run now, if any.
    Recovery poll(uint32_t now,uint8_t mask){
        mask&=15;holding=Recovery::None;secondsLeft=0;
        if(pending!=Recovery::None&&int32_t(now-pendingUntil)>=0)pending=Recovery::None;
        const RecoveryCombo*c=nullptr;for(auto&k:RecoveryCombos)if(k.mask==mask)c=&k;
        if(!c){held=0;fired=false;return Recovery::None;}
        if(held!=mask){held=mask;heldAt=now;fired=false;}
        if(fired)return Recovery::None;
        uint32_t t=now-heldAt;
        if(t<c->holdMs){holding=c->action;secondsLeft=int((c->holdMs-t+999)/1000);return Recovery::None;}
        fired=true;
        if(c->confirm==Key::None){pending=Recovery::None;return c->action;}
        pending=c->action;pendingKey=c->confirm;pendingUntil=now+RecoveryConfirmMs;return Recovery::None;
    }
    // Feed short-press events. Returns the confirmed action, or None. Any other key cancels.
    Recovery confirm(Event e){
        if(pending==Recovery::None||e.key==Key::None)return Recovery::None;
        Recovery r=pending;pending=Recovery::None;
        return e.gesture==Gesture::Short&&e.key==pendingKey?r:Recovery::None;
    }
};
enum class Screen:uint8_t {Normal,Adjust,Fault,Service,Info};
struct State {
    float water=NAN,target=38;bool valid=false,wifi=false,service=false,heatInhibited=true,logicalHeat=false,heatCall=false,restartHold=false;
    int ageMin=-1,primingS=-1; // V0.9
    uint8_t pump=0;uint16_t fault=0;
    char faultId[32]={},description[64]={},mode[24]={},feedback[40]={};
    char prompt[40]={}; // V0.9.3 recovery countdown / confirmation, shown on every screen
};
// V0.9.4u (27 Dec): larger text. Everything but the temperature used the 8 px font (~1 mm on the
// 1.28" panel). Now: heading and all lines at 2x (16 px), temperature at 5x (40 px), two fixed
// lines, and two rotating lines that page every PageMs through the remaining information.
static constexpr unsigned PageMs=3000, PageCols=16, MaxPages=6;
struct View {Screen screen=Screen::Normal;char heading[16]={},large[12]={},row[2][PageCols+1]={},
    pages[MaxPages][2][PageCols+1]={};uint8_t pageCount=0,page=0;bool blank=false;};
inline void copy(char*dest,size_t size,const char*source){snprintf(dest,size,"%s",source);}
// Screen blackout. Goes dark after SPA_TOPSIDE_SCREEN_TIMEOUT_MS with no new button press.
// The press that wakes the screen only wakes it: the caller passes 0 to the button handler
// until every button has been released for 100 ms. Fault or Service wakes it and keeps it lit.
class Screensaver {
    bool asleep=false,swallow=false,started=false;uint8_t previous=0;uint32_t last=0,releasedAt=0;
public:
    bool dark()const{return asleep;}
    // Call every loop with the raw button mask. Returns true when this sample must be ignored.
    bool input(uint32_t now,uint8_t pressed,bool urgent,uint32_t timeoutMs=SPA_TOPSIDE_SCREEN_TIMEOUT_MS){
        pressed&=15;
        if(!started){started=true;last=now;}
        bool newPress=(pressed&~previous)!=0;previous=pressed;
        if(newPress){if(asleep){asleep=false;swallow=true;releasedAt=now;}last=now;}
        if(urgent){asleep=false;last=now;}
        if(swallow){if(pressed)releasedAt=now;else if(uint32_t(now-releasedAt)>=100)swallow=false;}
        if(!asleep&&timeoutMs&&uint32_t(now-last)>=timeoutMs)asleep=true;
        return swallow;
    }
};
// Adds one rotating page: two lines of at most 16 characters.
inline void addPage(View&v,const char*a,const char*b=""){
    if(v.pageCount>=MaxPages)return;
    snprintf(v.pages[v.pageCount][0],PageCols+1,"%s",a);snprintf(v.pages[v.pageCount][1],PageCols+1,"%s",b);v.pageCount++;
}
// Word-wraps a message over as many 2-line pages as it needs.
inline void addMessage(View&v,const char*text){
    char line[2][PageCols+1]={};int row=0;size_t len=0;const char*p=text;
    while(*p&&v.pageCount<MaxPages){
        while(*p==' ')p++;
        const char*e=p;while(*e&&*e!=' ')e++;
        size_t w=size_t(e-p);if(w>PageCols)w=PageCols;
        if(len&&len+1+w>PageCols){if(++row==2){addPage(v,line[0],line[1]);memset(line,0,sizeof(line));row=0;}len=0;}
        if(len)line[row][len++]=' ';
        memcpy(line[row]+len,p,w);len+=w;line[row][len]=0;p=e;
    }
    if(line[0][0])addPage(v,line[0],line[1]);
}
inline bool viewHas(const View&v,const char*t){
    if(strstr(v.heading,t)||strstr(v.large,t)||strstr(v.row[0],t)||strstr(v.row[1],t))return true;
    for(unsigned i=0;i<v.pageCount;i++)if(strstr(v.pages[i][0],t)||strstr(v.pages[i][1],t))return true;
    return false;
}
class Model {
    bool adjusting=false,info=false;uint32_t interaction=0;
    static void finish(View&v,const State&s,uint32_t now){
        // A recovery prompt or button feedback replaces the rotating pages while it is showing.
        if(s.prompt[0]||s.feedback[0]){v.pageCount=0;addMessage(v,s.prompt[0]?s.prompt:s.feedback);}
        v.page=v.pageCount?uint8_t((now/PageMs)%v.pageCount):0;
    }
public:
    void noteInteraction(uint32_t now){if(adjusting||info)interaction=now;}
    void acceptedTemperature(uint32_t now){adjusting=true;info=false;interaction=now;}
    void information(uint32_t now){info=true;adjusting=false;interaction=now;}
    View view(const State&s,uint32_t now){
        View v;
        // Priority is derived entirely from the existing controller state.
        if(s.fault){
            v.screen=Screen::Fault;copy(v.heading,sizeof(v.heading),"FAULT");
            snprintf(v.large,sizeof(v.large),"F%u",s.fault);
            snprintf(v.row[0],sizeof(v.row[0]),"%.16s",s.faultId);
            copy(v.row[1],sizeof(v.row[1]),"HEAT INHIBITED");
            addMessage(v,s.description);addPage(v,"Reset: hold","Light+Down 5 s");
            finish(v,s,now);return v;
        }
        if(s.service){
            v.screen=Screen::Service;copy(v.heading,sizeof(v.heading),"SERVICE");copy(v.large,sizeof(v.large),"STOP");
            copy(v.row[0],sizeof(v.row[0]),"All outputs off");copy(v.row[1],sizeof(v.row[1]),"HEAT INHIBITED");
            addPage(v,"Exit: hold","Jets+Light 5 s");finish(v,s,now);return v;
        }
        if(uint32_t(now-interaction)>=PreviewMs){adjusting=false;info=false;}
        if(adjusting){
            v.screen=Screen::Adjust;copy(v.heading,sizeof(v.heading),"SET TEMP");snprintf(v.large,sizeof(v.large),"%.1f C",s.target);
            copy(v.row[0],sizeof(v.row[0]),"Up/Down: 0.5 C");finish(v,s,now);return v;
        }
        if(info){
            v.screen=Screen::Info;copy(v.heading,sizeof(v.heading),"INFO");copy(v.large,sizeof(v.large),"V0.9.4");
            copy(v.row[0],sizeof(v.row[0]),"Settings:");copy(v.row[1],sizeof(v.row[1]),"web dashboard");finish(v,s,now);return v;
        }
        copy(v.heading,sizeof(v.heading),s.wifi?"SPA WATER":"NO WI-FI");   // offline stays visible
        if(s.valid&&isfinite(s.water))snprintf(v.large,sizeof(v.large),"%.1f C",s.water);else copy(v.large,sizeof(v.large),"--.- C");
        snprintf(v.row[0],sizeof(v.row[0]),"Target %.1f C",s.target);
        copy(v.row[1],sizeof(v.row[1]),s.heatInhibited?(s.logicalHeat?"Demand: blocked":"HEAT INHIBITED"):(s.logicalHeat?"Heating":s.heatCall?"Heater check":"Heat idle"));
        // Rotating pages, most important first. V0.9: priming countdown, reading age.
        char a[32],b[32];   // addPage() trims to 16 characters
        if(s.primingS>=0){snprintf(a,sizeof(a),"Priming %d:%02d",s.primingS/60,s.primingS%60);addPage(v,a,"heater off");}
        if(s.restartHold&&s.primingS<0)addPage(v,"Restart: hold","Up+Down 3 s");
        if(!s.valid&&s.ageMin<0)addPage(v,"Checking","temperature...");
        else if(s.valid&&s.ageMin>=5){snprintf(b,sizeof(b),"%d min ago",s.ageMin);addPage(v,"Updated",b);}
        snprintf(a,sizeof(a),"Pump %s",s.pump==2?"HIGH":s.pump==1?"LOW":"OFF");snprintf(b,sizeof(b),"Wi-Fi %s",s.wifi?"OK":"OFFLINE");addPage(v,a,b);
        addPage(v,"Mode",s.mode);
        finish(v,s,now);return v;
    }
};
}
