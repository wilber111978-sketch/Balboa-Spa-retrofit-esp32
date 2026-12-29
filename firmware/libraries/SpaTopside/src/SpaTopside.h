#pragma once
#define SPA_LIVE_EXTERNAL_ENTRYPOINTS 1
#define SPA_LIVE_VERSION "0.9.4-topside"
#define SPA_LIVE_BUILD "gc9a01-ui-7"   // V0.9.4u: larger text, rotating lines
#include <SpaLiveApi.h>
#include "TopsideModel.h"
#include "TopsideDisplay.h"
static topside::Buttons topsideButtons;
static topside::Model topsideModel;
static topside::Screensaver topsideScreensaver;
static topside::RecoveryInput topsideRecovery;
static char topsideFeedback[40]={};static uint32_t topsideFeedbackAt=0;
static void topsideMessage(const char*text){topside::copy(topsideFeedback,sizeof(topsideFeedback),text);topsideFeedbackAt=millis();}
static uint8_t topsideLightPending=0;   // colour chosen with taps, waiting for the lamp (0 = none)
static void topsideLightService(){
    if(!topsideLightPending)return;
    if(!lightOn||serviceMode||spa.fault!=FaultCode::NONE){topsideLightPending=0;return;}
    if(lightQueueLen||inputLocked(false))return;   // lamp still stepping / 2 s lockout: keep waiting
    const uint8_t p=topsideLightPending;topsideLightPending=0;
    if(p!=lightProgram){String r=executeCommand("lightprog "+String(p));
        if(r.startsWith("OK")){std::string rec=std::string("light colour ")+lightColourName(p);liveRecord("TOPSIDE_REQUEST",rec.c_str());}}
}
static bool topsideCommand(topside::Event e){
    using topside::Key;using topside::Gesture;
    if(e.key==Key::None)return false;
    topsideModel.noteInteraction(millis());
    // V0.9.4: Light works like the OEM panel. Tap: on, then each tap = next colour. Hold: off
    // (hold while off still opens information). Colour taps are queued through the lamp's 2 s
    // input lockout and its stepping instead of being refused; topsideLightService applies them.
    const bool lightUsable=!serviceMode&&spa.fault==FaultCode::NONE&&storageHealthy;
    if(e.key==Key::Light&&e.gesture==Gesture::Long){
        if(!lightOn||!lightUsable){topsideModel.information(millis());return true;}
        topsideLightPending=0;String r=executeCommand("light off");
        const bool ok=r.startsWith("OK");topsideMessage(ok?"Light off":"Rejected: controller");
        if(ok)liveRecord("TOPSIDE_REQUEST","light off");
        return ok;
    }
    if(e.key==Key::Light&&e.gesture==Gesture::Short&&lightOn&&lightUsable){
        uint8_t base=topsideLightPending?topsideLightPending:lightProgram;
        topsideLightPending=base%LIGHT_PROGRAM_COUNT+1;
        topsideMessage((String("Light: ")+lightColourName(topsideLightPending)).c_str());
        topsideLightService();return true;
    }
    // V0.9: Temp +/- during priming ends priming (as on the OEM panel).
    if((e.key==Key::Up||e.key==Key::Down)&&primingActive){executeCommand("primeend");topsideMessage("Priming ended");return true;}
    if((e.key==Key::Jets||e.key==Key::Light)&&e.gesture!=Gesture::Short)return false;
    // Same normal-command lockouts as the live API, stricter than raw serial.
    if(serviceMode||spa.fault!=FaultCode::NONE||!storageHealthy){topsideMessage("Rejected: fault / Service / settings");return false;}
    String command;
    if(e.key==Key::Jets)command=spa.requestedPump==PumpMode::OFF?"low":spa.requestedPump==PumpMode::LOW_SPEED?"high":"off";
    else if(e.key==Key::Light)command="light";
    else {
        topsideModel.acceptedTemperature(millis()); // show current selection even at a limit
        float next=config.setpointC+(e.key==Key::Up?0.5f:-0.5f);
        if(!isfinite(next)||next<20||next>USER_MAX_SETPOINT_C){topsideMessage("Target limit reached");return false;}
        command="setpoint "+String(next,1);
    }
    bool stop=command=="off"||(e.key==Key::Light&&spa.light);
    if(!stop&&liveCommandSeen&&uint32_t(millis()-liveLastCommandMs)<250){topsideMessage("Rejected: requests too fast");return false;}
    String result=executeCommand(command);
    if(!result.startsWith("OK")){topsideMessage(result.startsWith("REJECTED: input lockout")?"Wait 2 s between presses":"Rejected: controller / storage");return false;}
    if(!stop){liveCommandSeen=true;liveLastCommandMs=millis();}
    if(e.key==Key::Up||e.key==Key::Down)topsideModel.acceptedTemperature(millis());
    topsideMessage("Request accepted");liveRecord("TOPSIDE_REQUEST",command.c_str());return true;
}
// V0.9.3 recovery at the tub; every action goes through the controller's normal checks.
static void topsideRecover(topside::Recovery r){
    using topside::Recovery;String res;const char*msg="";
    if(r==Recovery::AckRestart){
        if(!heaterRestartHold)msg="No restart hold to clear";
        else msg=liveRestartAck()?"Restart acknowledged":"Refused: priming/fault/Service";
    }else if(r==Recovery::ResetFault){
        if(spa.fault==FaultCode::NONE)msg="No fault to reset";
        else{res=executeCommand("resetfault");msg=res.startsWith("OK")?"Fault reset":res.startsWith("REJECTED: unsafe")?"Refused: cause still present":"Refused: see dashboard";}
    }else if(r==Recovery::ExitService){
        if(!serviceMode)msg="Not in Service Mode";
        else{res=executeCommand("service off confirm");msg=res.startsWith("OK")?"Service Mode off":"Refused: fault or update active";}
    }else if(r==Recovery::EmergencyStop){
        res=executeCommand("service on");msg=res.startsWith("OK")?"STOPPED: Service Mode on":"Stopped; save failed";
    }
    topsideMessage(msg);
    std::string rec=std::string(topside::recoveryName(r))+": "+msg;liveRecord("TOPSIDE_RECOVERY",rec.c_str());
}
inline void topsideInputs(uint32_t now,uint8_t pressed){
    topsideLightService();
    // A press while the screen is dark only wakes it: the button handler never sees it.
    // Fault/Service keep the screen lit.
    bool wakeOnly=topsideScreensaver.input(now,pressed,serviceMode||spa.fault!=FaultCode::NONE);
    uint8_t mask=wakeOnly?0:pressed;
    auto held=topsideRecovery.poll(now,mask);
    auto event=topsideButtons.poll(now,mask);
    if(held!=topside::Recovery::None){topsideRecover(held);return;}
    if(topsideRecovery.pending!=topside::Recovery::None&&event.key!=topside::Key::None){
        auto r=topsideRecovery.confirm(event);
        if(r!=topside::Recovery::None)topsideRecover(r);else topsideMessage("Cancelled");
        return;
    }
    if(topsideButtons.stuck)topsideMessage("Button stuck: release all buttons");
    else topsideCommand(event);
}
static topside::State topsideState(){
    // V0.9: show the last reading taken with water circulating, never stagnant probes.
    topside::State s;s.water=lastCirculatingWaterC;s.target=config.setpointC;
    s.valid=sensorsAcquired&&circulatingWaterValid&&tempA.status==SensorStatus::OK&&tempB.status==SensorStatus::OK&&
        uint32_t(millis()-tempA.lastUpdateMs)<=SENSOR_STALE_MS&&uint32_t(millis()-tempB.lastUpdateMs)<=SENSOR_STALE_MS&&isfinite(lastCirculatingWaterC);s.wifi=WiFi.status()==WL_CONNECTED;
    s.ageMin=circulatingWaterValid?int((millis()-lastCirculatingWaterMs)/60000UL):-1;
    s.primingS=primingActive?int((primingUntilMs-millis())/1000UL):-1;
    s.service=serviceMode;s.fault=(uint16_t)spa.fault;s.logicalHeat=spa.heaterSSR;s.heatCall=spa.thermostatHeating;
    s.pump=spa.actualPump==PumpMode::HIGH_SPEED?2:spa.actualPump==PumpMode::LOW_SPEED?1:0;
    // Display only. The main controller decides heater permission.
    s.heatInhibited=!LIVE_M7_PROFILE_FITTED||heaterRestartHold;
    auto f=liveFaultInfo(spa.fault);topside::copy(s.faultId,sizeof(s.faultId),f.id);topside::copy(s.description,sizeof(s.description),f.title);
    topside::copy(s.mode,sizeof(s.mode),heatMode==1?"Solar Priority":heatMode==2?"Manual":heatMode==3?"Solar only":"Heating OFF");
    if(uint32_t(millis()-topsideFeedbackAt)<3000)topside::copy(s.feedback,sizeof(s.feedback),topsideFeedback);
    s.restartHold=heaterRestartHold;
    if(topsideRecovery.holding!=topside::Recovery::None)
        snprintf(s.prompt,sizeof(s.prompt),"%.20s in %d s",topside::recoveryName(topsideRecovery.holding),topsideRecovery.secondsLeft);
    else if(topsideRecovery.pending!=topside::Recovery::None)
        snprintf(s.prompt,sizeof(s.prompt),"%s? Press %s",topsideRecovery.pending==topside::Recovery::ResetFault?"Reset fault":"Exit Service",
                 topsideRecovery.pendingKey==topside::Key::Jets?"JETS":"LIGHT");
    return s;
}
#if SPA_BENCH_DEMO
// Test/bench C++ hook only: no HTTP or serial injection route, absent from Main.
inline void topsideSimulateButtons(uint8_t pressed){topsideInputs(millis(),pressed);}
#endif
void setup(){spaLiveSetup();topside::displayBegin();}
void loop(){
    spaLiveLoop(); // controller fault evaluation always precedes UI work
#if defined(ARDUINO) && SPA_TOPSIDE_HARDWARE
    uint8_t pressed=0;for(unsigned i=0;i<4;i++)if(digitalRead(topside::ButtonPins[i])==LOW)pressed|=1<<i;
    topsideInputs(millis(),pressed);
#endif
    // Only small value copies here; no display.begin(), SPI, waits or rendering.
    topside::View view=topsideModel.view(topsideState(),millis());view.blank=topsideScreensaver.dark();
    topside::publish(view);
}
