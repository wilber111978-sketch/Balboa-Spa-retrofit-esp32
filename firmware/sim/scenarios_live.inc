// Live M7 commissioning-profile scenarios (build with -DFWSIM_LIVE_M7, plus -DFWSIM_NORMAL for L05).
#undef AT
#define AT(t, ...) Act{(double)(t), []{ __VA_ARGS__; }}
static bool cleanInv(){ return !M.lowHigh && !M.heatNoLow && !M.heatHigh && !M.chatter && M.uvNoPump < 0.5 && M.heatPriming == 0; }
static std::string inv(){ return F("inv lowHigh=%ld heatNoLow=%ld heatHigh=%ld chatter=%ld uvNoPump=%.1fs heatPriming=%.1fs", M.lowHigh, M.heatNoLow, M.heatHigh, M.chatter, M.uvNoPump, M.heatPriming); }
static void heatManual(double sp){ cmd("heatmode manual"); cmd(F("setpoint %.1f", sp).c_str()); cmd("ready"); }
void defineScenarios(){
#ifndef FWSIM_NORMAL
 S.push_back({"L01-good-flow-pulse-passes", 30*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;},
  {AT(1, heatManual(38))},
  []{return expect(cleanInv()&&M.livePassed&&!M.firstFaultCode&&M.heaterOn>=74&&M.heaterOn<=76.5,
     F("qualification passed=%d at %.0fs; heater on %.1fs (pulse only); max heater body %.2f; faults %d; %s", M.livePassed, M.livePassT, M.heaterOn, M.maxHeater, M.firstFaultCode, inv().c_str()));}});
 S.push_back({"L02-no-flow-pulse-faults", 30*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;P.flowFactor=0.0;},
  {AT(1, heatManual(38))},
  []{return expect(!M.livePassed&&M.firstFaultCode!=0&&M.heaterOn<=46.5&&M.maxHeater<44,
     F("no flow: passed=%d first fault %d at %.0fs; heater on %.1fs; max heater body %.2f", M.livePassed, M.firstFaultCode, M.firstFaultT, M.heaterOn, M.maxHeater));}});
 S.push_back({"L03-weak-flow-pulse-faults", 30*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;P.flowFactor=0.15;},
  {AT(1, heatManual(38))},
  []{return expect(!M.livePassed&&M.heaterOn<=46.5&&M.maxHeater<44,
     F("15%% flow: passed=%d first fault %d; heater on %.1fs; max heater body %.2f", M.livePassed, M.firstFaultCode, M.heaterOn, M.maxHeater));}});
 S.push_back({"L04-ssr-shorted-caught-by-proof", 30*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;P.ssrShort=true;},
  {AT(1, heatManual(38))},
  []{return expect(seen(FaultCode::HEATER_SSR_SUSPECT)&&!M.livePassed&&M.maxHeater<44&&strstr(faultDetail,"gap ")!=nullptr&&std::string(eventsText().c_str()).find("M7 SSR-off proof")!=std::string::npos&&std::string(eventsText().c_str()).find("HEAT CALL ON")!=std::string::npos,
     F("SSR short: SSR-suspect fault=%d at %.0fs; heater on %.1fs; max heater body %.2f; %s", seen(FaultCode::HEATER_SSR_SUSPECT), M.faultFirstT[15], M.heaterOn, M.maxHeater, faultDetail));}});
 S.push_back({"L06-element-open-no-response", 30*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;P.heaterOpen=true;},
  {AT(1, heatManual(38))},
  []{return expect(strstr(faultDetail,"no heat response")!=nullptr&&!M.livePassed&&M.firstFaultCode!=0,
     F("element open: passed=%d first fault %d at %.0fs", M.livePassed, M.firstFaultCode, M.firstFaultT));}});
 // V0.9.4k (5 Dec): "did not settle" gets one fresh test; a second failure still locks out.
 S.push_back({"L12-settle-fail-once-retest-passes", 40*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;},
  {AT(1, heatManual(38)), AT(530, P.sB={4,0.4}), AT(600, P.sB={0,0})},
  []{return expect(M.livePassed&&!M.firstFaultCode&&M.livePassT>700,
     F("disturbed first test: retested and passed=%d at %.0fs; faults %d", M.livePassed, M.livePassT, M.firstFaultCode));}});
 S.push_back({"L13-settle-fails-twice-locks-out", 40*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;},
  {AT(1, heatManual(38)), AT(530, P.sB={4,0.4}), AT(600, P.sB={0,0}), AT(880, P.sB={4,0.4}), AT(940, P.sB={0,0})},
  []{return expect(!M.livePassed&&seen(FaultCode::FLOW_SUSPECT)&&M.lockoutSeen&&strstr(faultDetail,"did not settle")!=nullptr,
     F("both tests disturbed: passed=%d fault 10=%d at %.0fs lockout=%d", M.livePassed, seen(FaultCode::FLOW_SUSPECT), M.faultFirstT[10], M.lockoutSeen));}});
 // V0.9.4l (14 Dec): weak heat signal - first test "no heat response", retest passes; a heater
 // that never warms the water still locks out after the retest (L06).
 S.push_back({"L14-no-response-once-retest-passes", 40*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;},
  {AT(1, heatManual(38)), AT(400, P.heaterOpen=true), AT(600, P.heaterOpen=false)},
  []{return expect(M.livePassed&&!M.firstFaultCode&&M.livePassT>800,
     F("no heat on first pulse: retested and passed=%d at %.0fs; faults %d", M.livePassed, M.livePassT, M.firstFaultCode));}});
 // V0.9.4n (26 Dec): "A/B difference too large" needs 2.5 s (five readings) out of range.
 S.push_back({"L15-brief-ab-glitch-while-heating-no-trip", 40*MIN_, 0.1, []{P.Ttub=30;P.heaterW=1500;},
  {AT(1, heatManual(38)), AT(1200, P.sA={4,-4.0}), AT(1201, P.sA={0,0})},
  []{return expect(M.livePassed&&!seen(FaultCode::FLOW_SUSPECT), F("1 s probe glitch while heating: passed=%d, dr fault %d", M.livePassed, seen(FaultCode::FLOW_SUSPECT)));}});
 S.push_back({"L16-sustained-ab-split-while-heating-trips", 40*MIN_, 0.1, []{P.Ttub=30;P.heaterW=1500;},
  {AT(1, heatManual(38)), AT(1200, P.sA={4,-1.6})},
  []{return expect(seen(FaultCode::FLOW_SUSPECT)&&strstr(faultDetail,"A/B difference")!=nullptr&&M.faultFirstT[10]>1200&&M.faultFirstT[10]<1210,
     F("sustained ~1.35 C split while heating: dr at %.1fs (split at 1200s): %s", M.faultFirstT[10], faultDetail));}});
 // V0.9.4s (27 Dec): one bad probe reading during the "heat with SSR off" check (end of circulation
 // ~358-420 s, and contactor settle after the pass at 585 s) must not lock out.
 S.push_back({"L19-probe-glitch-during-ssr-proof-no-trip", 20*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;},
  {AT(1, heatManual(38)), AT(385, P.sA={4,1.5}), AT(386, P.sA={0,0}), AT(600, P.sB={4,1.5}), AT(601, P.sB={0,0})},
  []{return expect(M.livePassed&&!seen(FaultCode::HEATER_SSR_SUSPECT)&&!M.firstFaultCode,
     F("1 s probe glitches during both SSR-off checks: passed=%d SSR-suspect %d first fault %d", M.livePassed, seen(FaultCode::HEATER_SSR_SUSPECT), M.firstFaultCode));}});
 S.push_back({"L07-jets-high-blocks-heater", 30*MIN_, 0.1, []{P.Ttub=34;P.heaterW=1500;},
  {AT(1, heatManual(38)), AT(60, cmd("high"))},
  []{return expect(cleanInv(),F("jets on HIGH during qualification: %s; heater on %.1fs", inv().c_str(), M.heaterOn));}});
#else
 // V0.9.4w (29 Dec): woken at 37.7 C with a 38.5 C setpoint the spa stood by, because Ready only
 // restarted heat 1 C below the setpoint. A wake now heats straight up to the setpoint.
 S.push_back({"L20-wake-just-below-setpoint-heats-up", 60*MIN_, 0.1, []{P.Ttub=37.7;P.heaterW=1500;},
  {AT(1, (cmd("heatmode manual"), cmd("setpoint 38.5"))), AT(60, cmd("wake"))},
  []{return expect(M.livePassed&&!M.firstFaultCode&&M.maxTub>=38.3,
     F("woken at 37.7: passed=%d at %.0fs; max %.2f; faults %d", M.livePassed, M.livePassT, M.maxTub, M.firstFaultCode));}});
 S.push_back({"L05-normal-heating-after-pass", 4*H_, 0.1, []{P.Ttub=34;P.heaterW=1500;},
  {AT(1, heatManual(38))},
  []{return expect(cleanInv()&&M.livePassed&&!M.firstFaultCode&&M.maxTub>=37.85&&M.maxTub<38.6,
     F("passed at %.0fs; heated 34->max %.2f final %.2f; heater %.2fh; %s", M.livePassT, M.maxTub, P.Ttub, M.heaterOn/3600, inv().c_str()));}});
 // V0.9.3: owner's spa as measured 2026-11-26: 1.5 kW, ~1500 L, high LOW-speed flow so the
 // heater opens only ~0.2 C between the probes. The old fixed 0.25 C check faulted here.
 S.push_back({"L08-weak-dT-real-spa-no-false-fault", 2*H_, 0.1, []{P.Ttub=20.5;P.heaterW=1500;P.tubKg=1500;P.flowLow=1.8;},
  {AT(1, heatManual(38))},
  []{return expect(cleanInv()&&M.livePassed&&!M.firstFaultCode&&M.heaterOn>3000&&P.Ttub>21.0,
     F("weak dT: passed=%d faults %d; heater %.0fs; tub 20.5->%.2f; %s", M.livePassed, M.firstFaultCode, M.heaterOn, P.Ttub, inv().c_str()));}});
 // V0.9.3 ride-through: a controller loop stall (2-5 s; longer resets via the 5 s watchdog)
 // pauses the heater but must not shut the spa down, during normal heating or the test.
 S.push_back({"L10-3s-stall-while-heating-no-fault", 2*H_, 0.1, []{P.Ttub=24;P.heaterW=1500;P.tubKg=400;P.flowLow=1.8;},
  {AT(1, heatManual(38)), AT(3600, P.hung=true), AT(3603, P.hung=false)},
  []{return expect(M.livePassed&&!M.firstFaultCode&&P.Ttub>28,
     F("3 s stall at 3600 s: faults %d; tub 24->%.2f", M.firstFaultCode, P.Ttub));}});
 S.push_back({"L11-3s-stall-during-heater-test-retries", 1*H_, 0.1, []{P.Ttub=24;P.heaterW=1500;P.tubKg=400;P.flowLow=1.8;},
  {AT(1, heatManual(38)), AT(200, P.hung=true), AT(203, P.hung=false)},
  []{return expect(M.livePassed&&!M.firstFaultCode&&M.livePassT>203,
     F("3 s stall in the pulse: passed=%d at %.0fs, faults %d", M.livePassed, M.livePassT, M.firstFaultCode));}});
 // Mid-run element failure: the A-B shift was already seen at SSR start, so the 45 min
 // tub-rise backup catches it (a dead element is a no-heat failure, not a hazard).
 S.push_back({"L09-element-fails-after-pass", 2*H_, 0.1, []{P.Ttub=20.5;P.heaterW=1500;P.tubKg=1500;P.flowLow=1.8;},
  {AT(1, heatManual(38)), AT(1200, P.heaterOpen=true)},
  []{return expect(M.livePassed&&seen(FaultCode::HEATER_CONTACTOR_FAULT)&&M.faultFirstT[14]>1200&&M.faultFirstT[14]<1200+45*60+60,
     F("element open mid-run at 1200s: caught by 45 min tub-rise backup: fault=%d at %.0fs", seen(FaultCode::HEATER_CONTACTOR_FAULT), M.faultFirstT[14]));}});
#endif
}
