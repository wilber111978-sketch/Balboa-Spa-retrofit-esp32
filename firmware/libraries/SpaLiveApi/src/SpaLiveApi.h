#pragma once
#include <sys/time.h>   // gettimeofday: fixed boot time for event timestamps (V0.9.4)
#ifndef SPA_LIVE_VERSION
#define SPA_LIVE_VERSION "0.9.2-live"
#endif
#ifndef SPA_LIVE_BUILD
#define SPA_LIVE_BUILD "live-api-2"
#endif
#include <LiveWebServer.h>
// Include the frozen baseline once, substituting only its entry-point/server
// symbols. No sensor, interlock, persistence, scheduling or relay code is forked.
#define BoundedWebServer LiveWebServer
#define setup spa062Setup
#define loop spa062Loop
#include <SpaController.h>
#undef loop
#undef setup
#undef BoundedWebServer
#include <ArduinoJson.h>
#include <set>
#include "WebAssets.h"

struct LiveFaultInfo { const char *id,*panel,*title,*trigger,*cause,*check; };
LiveFaultInfo liveFaultInfo(FaultCode code) {
    switch(code) {
    case FaultCode::TEMP_A_OPEN: case FaultCode::TEMP_A_SHORT: case FaultCode::TEMP_A_INVALID:
        return {"SENSOR_A_RANGE","Sn","Sensor A reading invalid","Sensor A failed voltage or temperature validation.","Sensor, connector or input circuit fault.","Isolate power and inspect Sensor A wiring and calibration."};
    case FaultCode::TEMP_B_OPEN: case FaultCode::TEMP_B_SHORT: case FaultCode::TEMP_B_INVALID:
        return {"SENSOR_B_RANGE","Sn","Sensor B reading invalid","Sensor B failed voltage or temperature validation.","Sensor, connector or input circuit fault.","Isolate power and inspect Sensor B wiring and calibration."};
    case FaultCode::TEMP_DISAGREE:return {"SENSOR_MISMATCH","Sn","Heater sensors disagree","The baseline disagreement timer tripped.","Probe mismatch or uneven circulation.","Check both probes and circulation before acknowledgement."};
    case FaultCode::OVERTEMP:return {"OVER_TEMP","OH","Overtemperature lockout","A raw or filtered probe reached the baseline temperature trip.","Unintended heat, circulation or sensor fault.","Keep heating isolated; check with an independent thermometer."};
    case FaultCode::RAPID_TEMP_RISE:return {"RAPID_TEMP_RISE","dr","Rapid temperature rise","A probe rose faster than the water can heat.","Probe connection glitch, air lock or no flow.","Check probe plugs and circulation. It retries after 15 min; 3 in 24 h latches."};
    case FaultCode::FLOW_SUSPECT:return {"NO_FLOW_SUSPECTED","dr","Thermal/flow anomaly","Baseline thermal-rate protection tripped.","Restricted flow, low water or probe problem.","Inspect circulation and the protective system before reset."};
    case FaultCode::SENSOR_STALE:return {"SENSOR_STALE","Sn","Sensor updates stale","A probe timestamp exceeded the baseline freshness limit.","Delayed control loop or acquisition failure.","Inspect acquisition timing and recorded events."};
    case FaultCode::WATCHDOG_RESET:return {"WATCHDOG_RECOVERY","","Watchdog/restart lockout","Watchdog or panic recovery requires acknowledgement.","Task stall or controller instability.","Inspect reset history; acknowledge then separately exit Service Mode."};
    case FaultCode::POWER_FAULT:return {"POWER_FAULT","","Power recovery lockout","Baseline brownout recovery latched a fault.","Supply instability.","Inspect control power before acknowledging."};
    case FaultCode::CONFIG_CORRUPT:return {"CONFIG_CORRUPT","","Settings integrity fault","Baseline settings validation or save verification failed.","Corrupt settings or failed NVS storage.","Repair stored settings deliberately; no automatic erase is provided."};
    case FaultCode::ADC_FAILURE:return {"ADC_FAILURE","Sn","ADC acquisition failure","ADC initialization or checked conversion failed.","ADC, I2C wiring or power fault.","Check the acquisition circuit and restart after repair."};
    case FaultCode::HIGH_LIMIT_OPEN:return {"HIGH_LIMIT_OPEN","","High-limit circuit open","The baseline high-limit input is not permissive.","Thermal protection or safety wiring fault.","Verify the independent protection before reset."};
    case FaultCode::HEATER_CONTACTOR_FAULT:return {"HEATER_NO_RESPONSE","","Heater not heating","With the heater on and the pump on LOW, the sensors did not show heat: no A-B shift within 3 min, or under 0.15 C tub rise in 45 min.","Element open, SSR, contactor or LOW spare pole not making, or sensors not seeing the heater.","Check the heater circuit and both sensors, then reset. The event log says which check tripped."};
    case FaultCode::HEATER_SSR_SUSPECT:return {"HEATER_SSR_SUSPECT","","Unexpected heat with heater off","Temperature rose with the contactor closed but the SSR off.","SSR shorted or leaking, or a wiring fault powering the element.","Isolate heater power and test the SSR before resetting."};
    default:return {"CONTROLLER_FAULT","","Controller protection fault","A baseline protection latched a fault.","See the internal numeric code and baseline report.","Inspect the cause before requesting acknowledgement."};
    }
}
const char *livePump(PumpMode p){return p==PumpMode::LOW_SPEED?"LOW":p==PumpMode::HIGH_SPEED?"HIGH":"OFF";}
const char *liveMode(){return heatMode==1?"SOLAR_PRIORITY":heatMode==2?"MANUAL":heatMode==3?"SOLAR_ONLY":"OFF";}
std::string liveTime(uint8_t hour){char out[6];snprintf(out,sizeof out,"%02u:00",(unsigned)(hour%24));return out;}
std::string liveJSON(JsonDocument &d){std::string out;serializeJson(d,out);return out;}
void liveSend(int code,JsonDocument &d){web.send(code,"application/json",String(liveJSON(d).c_str()));}
void liveReply(int code,const char *message,bool accepted=false){JsonDocument d;d["accepted"]=accepted;d["message"]=message;liveSend(code,d);}
template<class T> void liveNumber(T dest,float value){if(isfinite(value))dest=value;else dest=nullptr;}
bool liveInputsSafe(){return configurationValid&&storageHealthy&&(SPA_BENCH_DEMO||adcAvailable)&&
    tempA.status==SensorStatus::OK&&tempB.status==SensorStatus::OK&&isfinite(tempA.rawC)&&isfinite(tempB.rawC)&&
    isfinite(tempA.filteredC)&&isfinite(tempB.filteredC)&&millis()-tempA.lastUpdateMs<=SENSOR_STALE_MS&&millis()-tempB.lastUpdateMs<=SENSOR_STALE_MS&&
    fmax(tempA.rawC,tempB.rawC)<ABSOLUTE_TEMP_TRIP_C&&fmax(tempA.filteredC,tempB.filteredC)<ABSOLUTE_TEMP_TRIP_C&&
    fabs(tempA.filteredC-tempB.filteredC)<TEMP_DIFF_INHIBIT_C&&(!(SPA_BENCH_DEMO||PIN_HIGH_LIMIT_OK>=0)||hardwareHighLimitOK());}
// V0.9.4: wall-clock time for events. Events keep uptime; once the clock is set (NTP) every event
// from this boot gets a real UTC timestamp worked back from its uptime. null before the first sync.
bool liveClockValid(){struct tm t;return spaLocalTime(&t);}   // V0.9.4t
// The boot time is fixed once, at the first valid clock reading, so a logged event keeps the same
// time on every refresh (recomputing "now minus age" jittered by a second).
int64_t liveBootEpochMs=0;
template<class T> void liveTimestamp(T dest,uint32_t atMs){
    if(!liveClockValid()){dest=nullptr;return;}
    if(!liveBootEpochMs){struct timeval tv;gettimeofday(&tv,nullptr);liveBootEpochMs=(int64_t)tv.tv_sec*1000+tv.tv_usec/1000-(int64_t)millis();}
    time_t when=(time_t)((liveBootEpochMs+(int64_t)atMs)/1000);struct tm u;gmtime_r(&when,&u);
    char iso[24];strftime(iso,sizeof iso,"%Y-%m-%dT%H:%M:%SZ",&u);dest=(char*)iso;   // char* is copied
}
struct LiveEvent { uint32_t at=0; FaultCode fault=FaultCode::NONE; std::string id,title; float a=NAN,b=NAN,delta=NAN,target=NAN; PumpMode pump=PumpMode::OFF;bool heater=false,uv=false; };
LiveEvent liveEvents[8];uint8_t liveEventHead=0,liveEventCount=0;FaultCode liveObservedFault=FaultCode::NONE;
uint32_t liveLastCommandMs=0;bool liveCommandSeen=false;
void liveRecord(const char *id,const char *title,FaultCode fault=FaultCode::NONE){
    LiveEvent &r=liveEvents[liveEventHead];r.at=millis();r.fault=fault;r.id=id;r.title=title;
    r.a=tempA.filteredC;r.b=tempB.filteredC;r.delta=spa.tempDifference;r.target=config.setpointC;r.pump=spa.actualPump;r.heater=spa.heaterSSR;r.uv=spa.uv;
    liveEventHead=(liveEventHead+1)%8;if(liveEventCount<8)++liveEventCount;
}
// Shared by the dashboard and the topside (V0.9.3): the same checks either way.
bool liveRestartAck(){
    if(SPA_BENCH_DEMO||serviceMode||primingActive||spa.lockedOut||spa.fault!=FaultCode::NONE||
       !controlWatchdog||!liveInputsSafe()||spa.waterHot||spa.supplySag||spa.calibrationInhibit)return false;
    if(heaterRestartHold){heaterRestartHold=false;liveRecord("HEATER_RESTART_ACK","Heater restart hold acknowledged");}
    return true;
}

// V0.9.4: auto-resume after a power cut, like the OEM controller (boot, test, then heat).
// The 45 C manual-reset cut-out removes the controller's power too, so a power-up can follow an
// overheat trip. The hold is cleared automatically only when every check passes; otherwise it
// stays for a manual acknowledgement and History says which check failed.
static constexpr float AUTO_RESUME_MAX_BOOT_C = 40.0f;      // tube still hot = possible trip
static constexpr float AUTO_RESUME_MAX_SPLIT_C = 1.5f;      // probes must agree
static constexpr uint8_t AUTO_RESUME_MAX_STREAK = 2;        // resumes without 24 h clean running
static constexpr uint32_t AUTO_RESUME_SETTLE_MS = 60000UL;  // after boot, before deciding
static constexpr uint32_t AUTO_RESUME_GIVE_UP_MS = 15UL*60UL*1000UL;
bool autoResumeEnabled=true,autoResumeDecided=false,autoResumeBootCaptured=false;
uint8_t autoResumeStreak=0;float autoResumeBootMaxC=NAN;char autoResumeNote[96]="";
// V0.9.4p (27 Dec): a firmware upload or the dashboard Restart button is a PLANNED restart. It still
// sets the restart hold and runs every safety check, but it neither needs nor uses one of the two
// automatic resumes, which are for power cuts and trips (3 uploads in 2 days had used them up).
bool autoResumePlanned=false;
void autoResumeMarkPlanned(){if(prefs.begin("spa",false)){prefs.putUChar("arplan",1);prefs.end();}}
void autoResumeLoad(){if(prefs.begin("spa",false)){autoResumeEnabled=prefs.getUChar("autores",1)!=0;autoResumeStreak=prefs.getUChar("arstreak",0);
    autoResumePlanned=prefs.getUChar("arplan",0)!=0;if(autoResumePlanned)prefs.putUChar("arplan",0);prefs.end();}}
bool autoResumeSave(){if(!prefs.begin("spa",false))return false;bool ok=prefs.putUChar("autores",autoResumeEnabled?1:0)==1&&prefs.putUChar("arstreak",autoResumeStreak)==1;prefs.end();return ok;}
void autoResumeHold(const char*why){autoResumeDecided=true;snprintf(autoResumeNote,sizeof autoResumeNote,"Held: %s",why);
    std::string t=std::string("Auto-resume held: ")+why+". Acknowledge in Settings when checked.";liveRecord("HEATER_AUTO_RESUME_HELD",t.c_str());}
void autoResumeLoop(){
    const uint32_t up=millis()-v09BootMs;
    if(autoResumeStreak&&up>=24UL*3600UL*1000UL){autoResumeStreak=0;autoResumeSave();}   // a clean day resets it
    const bool aOk=tempA.status==SensorStatus::OK&&isfinite(tempA.filteredC),bOk=tempB.status==SensorStatus::OK&&isfinite(tempB.filteredC);
    if(!autoResumeBootCaptured&&aOk&&bOk){autoResumeBootCaptured=true;autoResumeBootMaxC=fmaxf(tempA.filteredC,tempB.filteredC);}  // stagnant tube at power-up
    if(SPA_BENCH_DEMO||!heaterRestartHold||autoResumeDecided)return;
    if(!autoResumeEnabled){autoResumeDecided=true;snprintf(autoResumeNote,sizeof autoResumeNote,"Off: acknowledge manually");return;}
    if(primingActive||up<AUTO_RESUME_SETTLE_MS)return;
    if(resetReason!=ESP_RST_POWERON&&resetReason!=ESP_RST_SW){autoResumeHold("restart was not a power cut or deliberate restart");return;}
    if(spa.fault!=FaultCode::NONE){autoResumeHold("a fault is active");return;}
    if(serviceMode)return;   // an upload leaves Service Mode on: decide once it is exited
    if(!autoResumePlanned&&autoResumeStreak>=AUTO_RESUME_MAX_STREAK){autoResumeHold("2 automatic resumes already without a clean day");return;}
    if(!autoResumeBootCaptured||!aOk||!bOk){if(up>=AUTO_RESUME_GIVE_UP_MS)autoResumeHold("temperature probes not reading normally");return;}
    if(!(autoResumeBootMaxC<AUTO_RESUME_MAX_BOOT_C)){char w[64];snprintf(w,sizeof w,"heater tube read %.1f C at power-up",autoResumeBootMaxC);autoResumeHold(w);return;}
    if(fabsf(tempA.filteredC-tempB.filteredC)>AUTO_RESUME_MAX_SPLIT_C){char w[64];snprintf(w,sizeof w,"probes disagree by %.1f C",fabsf(tempA.filteredC-tempB.filteredC));autoResumeHold(w);return;}
    if(!liveRestartAck()){if(up>=AUTO_RESUME_GIVE_UP_MS)autoResumeHold("controller safety checks not clear");return;}   // retry until then
    autoResumeDecided=true;if(!autoResumePlanned){autoResumeStreak++;autoResumeSave();}
    snprintf(autoResumeNote,sizeof autoResumeNote,autoResumePlanned?"Resumed after a planned restart (tube %.1f C at power-up)":"Resumed automatically (tube %.1f C at power-up)",autoResumeBootMaxC);
    liveRecord("HEATER_AUTO_RESUME",(std::string(autoResumeNote)+"; heater test runs before heating").c_str());
}
void liveObserveFault(){if(spa.fault!=liveObservedFault){liveObservedFault=spa.fault;if(spa.fault!=FaultCode::NONE){auto info=liveFaultInfo(spa.fault);
    if(faultDetail[0]){std::string t=std::string(info.title)+" - "+faultDetail;liveRecord(info.id,t.c_str(),spa.fault);}else liveRecord(info.id,info.title,spa.fault);}
    faultDetail[0]=0;}}
void liveFaultJSON(JsonObject d,FaultCode code,const LiveEvent *record=nullptr){
    auto info=liveFaultInfo(code);d["panel_code"]=info.panel;d["id"]=info.id;d["title"]=info.title;
    if(record&&record->title!=info.title)d["detail"]=record->title.size()>strlen(info.title)+3?record->title.substr(strlen(info.title)+3):record->title;   // V0.9.4k: why it tripped
    d["internal_code"]=(uint16_t)code;
    d["trigger_condition"]=info.trigger;d["probable_causes"].to<JsonArray>().add(info.cause);d["recommended_checks"].to<JsonArray>().add(info.check);
    d["severity"]="FAULT";d["resettable"]=liveInputsSafe();d["retry_count"]=0;
    {uint32_t at=record?record->at:millis();liveTimestamp(d["timestamp"],at);d["uptime_ms"]=at;}d["capture_phase"]="observed after baseline safety processing";
    auto snapshot=d["snapshot"].to<JsonObject>();liveNumber(snapshot["sensor_a_c"],record?record->a:tempA.filteredC);liveNumber(snapshot["sensor_b_c"],record?record->b:tempB.filteredC);
    liveNumber(snapshot["delta_t_c"],record?record->delta:spa.tempDifference);liveNumber(snapshot["setpoint_c"],record?record->target:config.setpointC);
    snapshot["pump"]=livePump(record?record->pump:spa.actualPump);snapshot["heater"]=record?record->heater:spa.heaterSSR;snapshot["uv"]=record?record->uv:spa.uv;
}
#ifndef SPA_MATTER
#define SPA_MATTER 0
#endif
// V0.9.4: Google Home pairing state, kept current by spaMatter::loop() (declared before SpaMatter.h).
bool liveMatterPaired=false;
// V0.9.4: pending dashboard restart (0 = none). Sent after the reply so the browser gets its answer.
uint32_t liveRestartAtMs=0;
bool liveRestartDone=false;   // host tests only
inline void liveRestartNow(){
    autoResumeMarkPlanned();   // V0.9.4p
#if defined(ARDUINO)
    ESP.restart();
#else
    liveRestartDone=true;
#endif
}
void liveState(){JsonDocument d;
    auto c=d["controller"].to<JsonObject>();c["online"]=true;c["uptime_s"]=millis()/1000;liveTimestamp(c["clock"],millis());c["firmware"]=SPA_BENCH_DEMO?SPA_LIVE_VERSION "-demo":SPA_LIVE_VERSION "-main";c["build"]=SPA_LIVE_BUILD;c["reset_reason"]=resetReason;c["watchdog_ok"]=controlWatchdog!=nullptr;
    auto t=d["temperature"].to<JsonObject>();liveNumber(t["water_c"],circulatingWaterValid?lastCirculatingWaterC:NAN);t["water_valid"]=circulatingWaterValid;if(circulatingWaterValid)t["water_age_s"]=(millis()-lastCirculatingWaterMs)/1000UL;else t["water_age_s"]=nullptr;liveNumber(t["probe_average_c"],spa.waterTemperature);t["target_c"]=config.setpointC;liveNumber(t["sensor_a_c"],tempA.filteredC);liveNumber(t["sensor_b_c"],tempB.filteredC);liveNumber(t["delta_t_c"],spa.tempDifference);liveNumber(t["rise_rate_c_min"],(tempA.rateCPerSec+tempB.rateCPerSec)*30);
    d["pump"]["requested"]=livePump(spa.requestedPump);d["pump"]["actual"]=livePump(spa.actualPump);
    d["heater"]["demand"]=spa.heaterDemand>0;d["heater"]["ssr_command"]=spa.heaterSSR;d["heater"]["safety_contactor"]=spa.heaterSafetyContactor;d["heater"]["allowed"]=LIVE_M7_NORMAL_HEATING&&spa.heatQualificationPassed;d["heater"]["call"]=spa.thermostatHeating;{int dd=0,mm=0;const bool fo=heatMode==1&&!wakeHeat&&!(spaClock(dd,mm)&&solarWindowOpen(mm));d["heater"]["band_c"]=heatBandC(fo);d["heater"]["wake_topup"]=wakeHeat&&wakeTopUp;}
    d["heater"]["physical_outputs_inhibited"]=!LIVE_M7_PROFILE_FITTED;d["heater"]["restart_hold"]=heaterRestartHold;d["heater"]["wake"]=wakeHeat;d["heater"]["auto_resume"]=autoResumeEnabled;d["heater"]["auto_resume_note"]=autoResumeNote;{HeatAim aim=currentHeatAim();if(isfinite(aim.targetC))d["heater"]["aim_c"]=aim.targetC;else d["heater"]["aim_c"]=nullptr;d["heater"]["aim"]=aim.reason;if(aim.untilHour>=0){char hh[6];snprintf(hh,sizeof hh,"%02d:00",aim.untilHour);d["heater"]["aim_until"]=hh;}else d["heater"]["aim_until"]=nullptr;}d["uv"]["on"]=spa.uv;d["light"]["on"]=spa.light;d["light"]["program"]=lightProgram;d["light"]["program_count"]=LIGHT_PROGRAM_COUNT;{auto progs=d["light"]["programs"].to<JsonArray>();for(uint8_t i=0;i<LIGHT_PROGRAM_COUNT;++i){auto o=progs.add<JsonObject>();o["name"]=LIGHT_COLOURS[i].name;o["colour"]=LIGHT_COLOURS[i].hex;}}if(lightOn)d["light"]["auto_off_s"]=(LIGHT_TIMEOUT_MS-(millis()-lightOnSinceMs))/1000UL;else d["light"]["auto_off_s"]=nullptr;auto v9=d["v09"].to<JsonObject>();v9["priming"]=primingActive;if(primingActive)v9["priming_s"]=(primingUntilMs-millis())/1000UL;else v9["priming_s"]=nullptr;v9["freeze_protect"]=freezeActive;v9["water_hot"]=spa.waterHot;v9["sensor_mismatch"]=spa.calibrationInhibit;v9["economy_floor_heat"]=floorHeatNeeded;v9["economy_floor_c"]=ECONOMY_FLOOR_C;v9["no_flow_retry"]=flowRetryPending;v9["temp_adc"]=SPA_TEMP_ADC_ADS1115?"ADS1115":"ONBOARD";
    d["m7"]["status"]=spa.fault==FaultCode::NONE?"CHECK":"FAULT";d["m7"]["flow_ok"]=LIVE_M7_PROFILE_FITTED&&spa.heatQualificationPassed;d["m7"]["note"]=SPA_BENCH_DEMO?"Simulated probe inputs":"Live two-probe qualification is unavailable in this build";
#if SPA_LIVE_M7
    {const m7::Phase ph=liveM7Cycle.phase();d["m7"]["phase"]=ph==m7::Phase::Idle?"IDLE":ph==m7::Phase::Passed?"PASSED":ph==m7::Phase::Failed?"FAILED":"TESTING";}
    switch(liveM7Cycle.phase()){
      case m7::Phase::Idle: d["m7"]["note"]="Awaiting heat demand";break;
      case m7::Phase::Circulating: d["m7"]["note"]="Circulating and checking for unintended heat";break;
      case m7::Phase::Pulse: d["m7"]["note"]="Timed heater pulse";break;
      case m7::Phase::Observing: d["m7"]["note"]="Heater off; observing both probes";break;
      case m7::Phase::Passed: d["m7"]["note"]="Qualification passed";break;
      case m7::Phase::Failed: d["m7"]["note"]="Qualification failed";break;
    }
#endif
    d["m7"]["high_limit_input_configured"]=PIN_HIGH_LIMIT_OK>=0;
    d["m7"]["rail_reference_configured"]=RAIL_REF_FITTED;
    d["m7"]["supply_monitor_configured"]=SUPPLY_MON_FITTED;
    if(!SPA_BENCH_DEMO&&PIN_HIGH_LIMIT_OK>=0)d["m7"]["high_limit_ok"]=hardwareHighLimitOK();
    d["mode"]["heating"]=liveMode();d["mode"]["service"]=serviceMode;d["mode"]["demo"]=(bool)SPA_BENCH_DEMO;
    d["schedule"]["enabled"]=solarStart!=solarEnd;d["schedule"]["start"]=liveTime(solarStart);d["schedule"]["end"]=liveTime(solarEnd);auto days=d["schedule"]["days"].to<JsonArray>();for(int i=1;i<=7;++i)days.add(i);
    d["fault"]["active"]=spa.fault!=FaultCode::NONE;if(spa.fault!=FaultCode::NONE){const LiveEvent *record=nullptr;for(uint8_t n=0;n<liveEventCount;++n){const auto &r=liveEvents[(liveEventHead+7-n)%8];if(r.fault==spa.fault){record=&r;break;}}liveFaultJSON(d["fault"].as<JsonObject>(),spa.fault,record);}else{d["fault"]["id"]="";d["fault"]["panel_code"]="";d["fault"]["title"]="";}
    d["network"]["wifi_connected"]=WiFi.status()==WL_CONNECTED;d["network"]["rssi_dbm"]=WiFi.RSSI();d["network"]["matter_enabled"]=(bool)SPA_MATTER;d["network"]["matter_paired"]=liveMatterPaired;liveSend(200,d);
}
void liveCapabilities(){JsonDocument d;d["api_version"]=1;d["heater_commissioned"]=false;
#if defined(ARDUINO) && defined(SPA_OTA_PASSWORD)
    d["wifi_update"]=true;
#endif
    d["target"]["min"]=20;d["target"]["max"]=40;d["target"]["step"]=0.5;auto modes=d["heating_modes"].to<JsonArray>();modes.add("OFF");modes.add("SOLAR_PRIORITY");modes.add("MANUAL");modes.add("SOLAR_ONLY");d["wake"]=true;d["auto_resume"]=true;d["schedule"]["precision_minutes"]=60;d["schedule"]["weekdays_editable"]=false;d["schedule"]["enabled_by_window"]=true;d["events_max"]=8;d["simulation_inputs"]=(bool)SPA_BENCH_DEMO;d["restart"]=true;liveSend(200,d);}
void liveHistory(){JsonDocument d;auto list=d.to<JsonArray>();size_t size=2;for(uint8_t n=0;n<liveEventCount;++n){auto &r=liveEvents[(liveEventHead+7-n)%8];JsonDocument item;auto obj=item.to<JsonObject>();if(r.fault!=FaultCode::NONE)liveFaultJSON(obj,r.fault,&r);else{obj["id"]=r.id;obj["title"]=r.title;obj["severity"]="INFO";liveTimestamp(obj["timestamp"],r.at);obj["uptime_ms"]=r.at;}size_t next=measureJson(item)+1;if(size+next>3500)break;list.add(obj);size+=next;}liveSend(200,d);}
void liveDiagnostics(){JsonDocument d;d["raw_adc"]=nullptr;d["note"]="Raw ADC samples not retained by baseline; logical commands are not feedback.";d["heater_pins_inhibited"]=!LIVE_M7_PROFILE_FITTED;d["settings_healthy"]=storageHealthy;if(serviceMode){liveNumber(d["resistance_ohms"]["a"],tempA.resistance);liveNumber(d["resistance_ohms"]["b"],tempB.resistance);d["permissives"]["sensors_valid"]=liveInputsSafe();d["permissives"]["flow_ok"]=false;d["permissives"]["heater_allowed"]=false;}liveSend(200,d);}
bool liveFields(JsonObject obj,const char *fields,size_t count){if(obj.size()!=count)return false;for(auto kv:obj){std::string key=","+std::string(kv.key().c_str())+",";if(std::string(fields).find(key)==std::string::npos)return false;}return true;}
// ArduinoJson accepts duplicate keys/trailing text by design. Reject both
// before parsing commands; field names must be literal, not escaped aliases.
bool liveStrictObject(const std::string &raw){
    bool quoted=false,escape=false,ended=false;int depth=0;size_t quoteStart=0;std::set<std::string> keys;
    for(size_t i=0;i<raw.size();++i){char c=raw[i];
        if(ended){if(!isspace((unsigned char)c))return false;continue;}
        if(quoted){if(escape){escape=false;continue;}if(c=='\\'){escape=true;continue;}if(c=='"'){
            quoted=false;size_t next=i+1;while(next<raw.size()&&isspace((unsigned char)raw[next]))++next;
            if(depth==1&&next<raw.size()&&raw[next]==':'){std::string key=raw.substr(quoteStart,i-quoteStart);if(key.find('\\')!=std::string::npos||!keys.insert(key).second)return false;}
        }continue;}
        if(c=='"'){quoted=true;quoteStart=i+1;continue;}
        if(c=='{'||c=='['){if(depth==0&&c!='{')return false;++depth;}
        else if(c=='}'||c==']'){if(--depth<0)return false;if(depth==0)ended=true;}
        else if(depth==0&&!isspace((unsigned char)c))return false;
    }
    return ended&&!quoted&&!escape&&depth==0;
}

#if defined(ARDUINO) && defined(SPA_OTA_PASSWORD)
#include "SpaFirmwareUpdate.h"
#endif

void liveCommand(const std::string &path){
    JsonDocument d;auto error=deserializeJson(d,web.jsonBody(),DeserializationOption::NestingLimit(3));
    if(error||!liveStrictObject(web.jsonBody())||!d.is<JsonObject>()){liveReply(400,"Malformed JSON object");return;}
    auto obj=d.as<JsonObject>();String command;bool stop=false;
#if defined(ARDUINO) && defined(SPA_OTA_PASSWORD)
    if(path=="firmware-arm"){
        if(!liveFields(obj,",confirm,",1)||!obj["confirm"].is<bool>()||!obj["confirm"].as<bool>()){
            liveReply(400,"Expected confirm:true");return;
        }
        if(!spaUpdate::arm()){
            {std::string why=std::string("Upload window refused: ")+spaUpdate::refusal;liveRecord("OTA_REFUSED",why.c_str());liveReply(409,why.c_str());}return;
        }
        liveReply(200,"Wi-Fi upload ready for up to 10 minutes",true);return;
    }
#endif
    if(path=="restart"){
        // V0.9.4: deliberate reboot from Settings. Every output drops during the reboot; the
        // software reset keeps Service Mode, skips priming and re-arms the heater restart hold.
        if(!liveFields(obj,",confirm,",1)||!obj["confirm"].is<bool>()||!obj["confirm"].as<bool>()){
            liveReply(400,"Expected confirm:true");return;
        }
        liveRecord("RESTART_REQUESTED","Controller restart requested from the dashboard");
        liveRestartAtMs=millis()+1500UL;if(!liveRestartAtMs)liveRestartAtMs=1;
        liveReply(200,"Restarting; the dashboard reconnects in about 30 seconds",true);return;
    }
    if(path=="auto-resume"){
        if(!liveFields(obj,",enabled,",1)||!obj["enabled"].is<bool>()){liveReply(400,"Expected enabled only");return;}
        autoResumeEnabled=obj["enabled"].as<bool>();if(!autoResumeSave()){liveReply(500,"Setting not saved");return;}
        liveRecord("AUTO_RESUME_SETTING",autoResumeEnabled?"Auto-resume after power cut: on":"Auto-resume after power cut: off");
        liveReply(200,autoResumeEnabled?"Auto-resume on":"Auto-resume off",true);return;
    }
    if(path=="heater-restart-ack"){
        if(!liveFields(obj,",confirm,",1)||!obj["confirm"].is<bool>()||!obj["confirm"].as<bool>()){
            liveReply(400,"Expected confirm:true");return;
        }
        if(!liveRestartAck()){liveReply(409,"Finish priming and clear any fault or Service Mode before acknowledging");return;}
        if(autoResumeStreak){autoResumeStreak=0;autoResumeSave();}   // V0.9.4p: a person checked it
        liveReply(200,"Restart hold acknowledged; other heater checks still apply",true);return;
    }
    if(path=="target"){
        if(!liveFields(obj,",target_c,",1)||!obj["target_c"].is<double>()){liveReply(400,"Expected numeric target_c only");return;}
        double value=obj["target_c"].as<double>();if(!isfinite(value)||value<20||value>40||fabs(value*2-round(value*2))>1e-6){liveReply(422,"Target must be 20–40C in 0.5C UI steps");return;}command="setpoint "+String((float)value,1);
    }else if(path=="jets"){
        if(!liveFields(obj,",requested,",1)||!obj["requested"].is<const char*>()){liveReply(400,"Expected requested only");return;}
        std::string mode=obj["requested"].as<const char*>();if(mode!="OFF"&&mode!="LOW"&&mode!="HIGH"){liveReply(422,"Invalid requested speed");return;}command=mode=="OFF"?"off":mode=="LOW"?"low":"high";stop=mode=="OFF";
    }else if(path=="light"){
        bool withProgram=obj.size()==2;
        if(!(withProgram?liveFields(obj,",on,,program,",2):liveFields(obj,",on,",1))||!obj["on"].is<bool>()||(withProgram&&(!obj["program"].is<int>()||!obj["on"].as<bool>()))){liveReply(400,"Expected on, optional program with on:true");return;}
        bool desired=obj["on"].as<bool>();stop=!desired;
        if(withProgram){int p=obj["program"].as<int>();if(p<1||p>LIGHT_PROGRAM_COUNT){liveReply(422,"Invalid light program");return;}
            if(!lightOn){lightWantedProgram=(uint8_t)p;command="light on";}else command="lightprog "+String(p);}
        else if(desired!=spa.light)command=desired?"light on":"light off";
    }else if(path=="wake"){
        if(!liveFields(obj,",on,",1)||!obj["on"].is<bool>()){liveReply(400,"Expected on only");return;}
        command=obj["on"].as<bool>()?"wake":"standby";
    }else if(path=="mode"){
        if(!liveFields(obj,",heating,",1)||!obj["heating"].is<const char*>()){liveReply(400,"Expected heating only");return;}
        std::string mode=obj["heating"].as<const char*>();if(mode!="OFF"&&mode!="SOLAR_PRIORITY"&&mode!="MANUAL"&&mode!="SOLAR_ONLY"){liveReply(422,"Heating must be OFF, SOLAR_PRIORITY, SOLAR_ONLY or MANUAL");return;}command=mode=="OFF"?"heatmode off":mode=="MANUAL"?"heatmode manual":mode=="SOLAR_ONLY"?"heatmode solaronly":"heatmode solar";stop=mode=="OFF";
    }else if(path=="schedule"){
        if(!liveFields(obj,",enabled,,start,,end,,days,",4)||!obj["enabled"].is<bool>()||!obj["start"].is<const char*>()||!obj["end"].is<const char*>()||!obj["days"].is<JsonArray>()){liveReply(400,"Expected enabled,start,end,days");return;}
        auto parseHour=[](const char *time)->int{if(strlen(time)!=5||time[2]!=':'||time[3]!='0'||time[4]!='0'||time[0]<'0'||time[0]>'2'||time[1]<'0'||time[1]>'9')return -1;int h=(time[0]-'0')*10+time[1]-'0';return h<24?h:-1;};
        int start=parseHour(obj["start"]),end=parseHour(obj["end"]);auto days=obj["days"].as<JsonArray>();bool allDays=days.size()==7;uint8_t seen=0;for(auto day:days){if(!day.is<int>()||day.as<int>()<1||day.as<int>()>7){allDays=false;break;}seen|=1<<(day.as<int>()-1);}allDays=allDays&&seen==127;
        if(start<0||end<0||!allDays||obj["enabled"].as<bool>()!=(start!=end)){liveReply(422,"Only whole-hour daily windows are supported; equal endpoints disable");return;}command="window "+String(start)+"-"+String(end);
    }else if(path=="service-mode"){
        if(!liveFields(obj,",enabled,,confirm,",2)||!obj["enabled"].is<bool>()||!obj["confirm"].is<bool>()||!obj["confirm"].as<bool>()){liveReply(400,"Expected enabled and confirm:true");return;}bool enabled=obj["enabled"].as<bool>();command=enabled?"service on":"service off confirm";stop=enabled;
    }else if(path=="fault-reset"){
        if(!liveFields(obj,",confirm,",1)||!obj["confirm"].is<bool>()||!obj["confirm"].as<bool>()){liveReply(400,"Expected confirm:true");return;}command="resetfault";
    }else{liveReply(404,"Unknown high-level command");return;}
    bool exceptional=path=="service-mode"||path=="fault-reset";
    if(!stop&&!exceptional&&(serviceMode||spa.fault!=FaultCode::NONE||!storageHealthy)){liveReply(409,"Fault/Service/settings lockout");return;}
    if(!stop&&liveCommandSeen&&millis()-liveLastCommandMs<250){liveReply(429,"Command rate limited; refresh before retrying");return;}
    String result=command.length()?executeCommand(command):String("OK: already in requested state");
    if(!result.startsWith("OK")){liveReply(409,result.c_str());return;}
    if(!stop){liveCommandSeen=true;liveLastCommandMs=millis();}
    liveRecord("API_REQUEST",command.c_str());liveObserveFault();liveReply(200,result.c_str(),true);
}
void liveRoutes(){
#if defined(ARDUINO) && defined(SPA_OTA_PASSWORD)
    web.on("/api/firmware-arm",HTTP_POST,[](){if(webAuth())liveCommand("firmware-arm");});
#endif
    for(const auto &asset:spaAssets){const SpaAsset *p=&asset;web.on(asset.path,HTTP_GET,[p](){if(webAuth())web.sendAsset(p->type,p->data,p->size);});}
    web.on("/",HTTP_GET,[](){if(!webAuth())return;for(const auto &a:spaAssets)if(!strcmp(a.path,"/index.html")){web.sendAsset(a.type,a.data,a.size);return;}});
    web.on("/runtime.js",HTTP_GET,[](){if(webAuth())web.send(200,"text/javascript","export const runtime=Object.freeze({mode:'live',apiVersion:1});");});
    web.on("/api/state",HTTP_GET,[](){if(webAuth())liveState();});web.on("/api/capabilities",HTTP_GET,[](){if(webAuth())liveCapabilities();});
    web.on("/api/faults",HTTP_GET,[](){if(webAuth())liveHistory();});web.on("/api/diagnostics",HTTP_GET,[](){if(webAuth())liveDiagnostics();});
    for(const char *name:{"target","jets","light","mode","schedule","service-mode","fault-reset","heater-restart-ack","restart","wake","auto-resume"}){std::string route=name;web.on(("/api/"+route).c_str(),HTTP_POST,[route](){if(webAuth())liveCommand(route);});}
}
#include "SpaMatter.h"
void spaLiveSetup(){
    spa062Setup();
    autoResumeLoad();
#if defined(ARDUINO) && defined(SPA_OTA_PASSWORD)
    spaUpdate::beginVerification();
#endif
    liveRoutes();liveRecord("LIVE_API_STARTED",LIVE_M7_PROFILE_FITTED?"Live M7 commissioning profile present":"Live API started; heater outputs inhibited");
    if(heaterRestartHold){
        liveRecord("HEATER_RESTART_HOLD",resetReason==ESP_RST_POWERON||resetReason==ESP_RST_UNKNOWN
            ?(autoResumeEnabled?"Heater restart hold; auto-resume checks run after priming":"Heater restart hold; power-loss cause unknown")
            :"Heater restart hold; see controller reset reason");
    }
    liveObserveFault();
#if SPA_MATTER_ACTIVE
    spaMatter::begin();
    // Matter.begin() blocks for more than SENSOR_STALE_MS, and loop() checks timestamps before
    // acquiring, so every boot latched SENSOR_STALE (fault 22). Take a real fresh reading.
    readTemperatureSensors();
#endif
}
void spaLiveLoop(){
    spa062Loop();liveObserveFault();autoResumeLoop();
    if(liveRestartAtMs&&(int32_t)(millis()-liveRestartAtMs)>=0){liveRestartAtMs=0;liveRestartNow();}
#if defined(ARDUINO) && defined(SPA_OTA_PASSWORD)
    spaUpdate::verifyAfterLoop();
#endif
#if SPA_MATTER_ACTIVE
    spaMatter::loop();
#endif
}
#ifndef SPA_LIVE_EXTERNAL_ENTRYPOINTS
void setup(){spaLiveSetup();}
void loop(){spaLiveLoop();}
#endif
