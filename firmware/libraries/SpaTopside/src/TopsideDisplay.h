#pragma once
#include "TopsideModel.h"
namespace topside {
// Same render commands for the device and host framebuffer/mock.
// A canvas implementation supplies fillScreen/setCursor/setText.../print.
template<class Canvas> void paintStrip(Canvas& c,const View&v,int y){
    c.fillScreen(0);c.setTextWrap(false);
    uint16_t accent=v.screen==Screen::Fault?0xf800:v.screen==Screen::Service?0xfd20:0x07ff;
    auto text=[&](const char*value,int top,unsigned size,uint16_t color){
        if(top+int(8*size)<=y||top>=y+8)return;
        // Keep text inside the round 240x240 active area: clip to the chord at the row's worst edge.
        int edge=top+int(8*size)<120?top:(top>=120?top+int(8*size):120);
        int dy=edge-120;int half=int(sqrtf(float(120*120-dy*dy)))-4;
        unsigned maxChars=unsigned((2*half)/int(6*size));
        char clipped[24];snprintf(clipped,sizeof(clipped),"%.*s",(int)(maxChars<23?maxChars:23),value);
        int width=(int)strlen(clipped)*6*int(size);
        c.setTextColor(color);c.setTextSize(size);c.setCursor((240-width)/2,top-y);c.print(clipped);
    };
    text(v.heading,24,2,accent);
    text(v.large,48,strlen(v.large)<=6?5:4,0xffff);
    text(v.row[0],102,2,0xffff);
    text(v.row[1],126,2,accent);
    if(v.pageCount){const auto&p=v.pages[v.page<v.pageCount?v.page:0];text(p[0],154,2,0xffff);text(p[1],178,2,0xffff);}
    // Page dots so it is clear the lines rotate.
    if(v.pageCount>1&&206+8>y&&206<y+8)for(unsigned i=0;i<v.pageCount;i++){
        char d[2]={char(i==v.page?'o':'.'),0};c.setTextColor(i==v.page?accent:0x8410);c.setTextSize(1);
        c.setCursor(int(120-v.pageCount*5+i*10),206-y);c.print(d);
    }
}}  // namespace topside
#if defined(ARDUINO) && SPA_TOPSIDE_HARDWARE
#include <Adafruit_GC9A01A.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
namespace topside {
static portMUX_TYPE viewMux=portMUX_INITIALIZER_UNLOCKED;
static View pendingView;static bool hasView=false;
static uint32_t urgentGeneration=0;
static bool taskStarted=false;
inline void publish(const View&v){
    portENTER_CRITICAL(&viewMux);
    if(hasView&&v.screen!=pendingView.screen)++urgentGeneration;
    pendingView=v;hasView=true;
    portEXIT_CRITICAL(&viewMux);
}
inline View readView(uint32_t&generation){
    View v;portENTER_CRITICAL(&viewMux);v=pendingView;generation=urgentGeneration;portEXIT_CRITICAL(&viewMux);return v;
}
static void displayTask(void*){
    // All SPI allocation, hardware reset and library delays belong to this task.
    SPIClass spi(FSPI);spi.begin(Sclk,-1,Mosi,Cs);
    Adafruit_GC9A01A lcd(&spi,Dc,Cs,Reset);
    GFXcanvas16 strip(240,8); // 3840 bytes; allocated once, no full framebuffer
    if(!strip.getBuffer()){vTaskDelete(nullptr);return;}
    lcd.begin(24000000);lcd.setRotation(SPA_TOPSIDE_ROTATION&3);
    auto backlight=[](bool on){
#if SPA_TOPSIDE_BACKLIGHT_VERIFIED
        digitalWrite(Backlight,on?HIGH:LOW); // logic ENABLE input only; never LED current
#else
        (void)on;
#endif
    };
    backlight(true);
    View last={};bool first=true,dark=false;
    for(;;){
        uint32_t generation;View v=readView(generation);
        if(v.blank){
            // Blackout: backlight off, then panel display off (0x28). RAM keeps its contents.
            if(!dark){backlight(false);lcd.sendCommand(0x28);dark=true;}
            last=v;first=false;vTaskDelay(pdMS_TO_TICKS(RefreshMs));continue;
        }
        if(first||memcmp(&last,&v,sizeof(v))){
            for(int y=0;y<240;y+=8){
                uint32_t currentGeneration;View current=readView(currentGeneration);
                if(currentGeneration!=generation){v=current;generation=currentGeneration;y=0;}
                paintStrip(strip,v,y);
                lcd.startWrite();lcd.setAddrWindow(0,y,240,8);lcd.writePixels(strip.getBuffer(),240*8);lcd.endWrite();
                vTaskDelay(1); // yield between bounded strips; no core/controller locks
            }
            last=v;first=false;
            // Wake: the fresh frame is already painted, so turn the panel on (0x29), then the backlight.
            if(dark){lcd.sendCommand(0x29);backlight(true);dark=false;}
        }
        vTaskDelay(pdMS_TO_TICKS(RefreshMs));
    }
}
inline void displayBegin(){
    // CS deasserted, backlight driver off before creating the worker.
    digitalWrite(Cs,HIGH);pinMode(Cs,OUTPUT);digitalWrite(Backlight,LOW);pinMode(Backlight,OUTPUT);
    for(int pin:ButtonPins)pinMode(pin,INPUT_PULLUP);
    taskStarted=xTaskCreatePinnedToCore(displayTask,"SpaDisplay",6144,nullptr,1,nullptr,0)==pdPASS;
    // Failure is a peripheral issue, never a new controller fault or reset request.
}
}
#else
namespace topside {
static View pendingView;static bool taskStarted=false;
inline void displayBegin(){taskStarted=false;}
inline void publish(const View&v){pendingView=v;}
}
#endif
