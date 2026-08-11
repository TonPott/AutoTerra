#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFiNINA.h>
#include <WiFiUdp.h>
#include <ArduinoOTA.h>
#include <ArduinoHA.h>
#include <Adafruit_TCS34725.h>
#include <RTClib.h>
#include <string.h>

#if __has_include("Credentials.h")
#include "Credentials.h"
#else
#include "../../../Credentials.example.h"
#define AUTOTERRA_USING_EXAMPLE_CREDENTIALS 1
#endif

constexpr uint8_t PIN_RTC_INT=2,PIN_IR_SEND=3,PIN_TCS_LED=4,PIN_FAN_PWM=6;
constexpr uint8_t PIN_RTC_32KHZ=8,PIN_PUMP_RELAY=11,PIN_LIQUID_SENSOR=A1,PIN_TCS_INT=A7;
constexpr uint8_t PIN_I2C_SDA=SDA,PIN_I2C_SCL=SCL;
constexpr uint8_t I2C_ADDRESS_TCS34725=0x29,I2C_ADDRESS_RTC=0x68;
constexpr uint8_t TCS_COMMAND_AUTO_INCREMENT=0x20,TCS_COMMAND_CLEAR_INTERRUPT=0x66;
constexpr uint8_t TCS_FAILURE_CONFIRMATIONS=3,HA_ENTITY_COUNT=23;
constexpr uint16_t TCS_SATURATION_CLEAR=62258,ENTITY_EXPIRE_SECONDS=30;
constexpr unsigned long LIQUID_MEASUREMENT_WINDOW_MS=2000UL,SENSOR_PUBLISH_INTERVAL_MS=10000UL;
constexpr unsigned long TCS_STALE_WINDOW_MS=2000UL,DEVICE_RECOVERY_INTERVAL_MS=10000UL;
constexpr unsigned long I2C_STARTUP_GRACE_MS=20000UL,I2C_STARTUP_RETRY_MS=10000UL;
constexpr unsigned long I2C_ALL_UNAVAILABLE_RECOVERY_MS=15000UL,MQTT_HARD_RECOVERY_MS=60000UL;
constexpr uint16_t NTP_LOCAL_PORT=2390,NTP_SERVER_PORT=123;
constexpr uint8_t NTP_PACKET_SIZE=48;
constexpr unsigned long NTP_REQUEST_TIMEOUT_MS=5000UL,NTP_RETRY_INTERVAL_MS=10000UL;
constexpr unsigned long NTP_RESYNC_INTERVAL_MS=86400000UL;
constexpr uint32_t NTP_TO_UNIX_EPOCH_SECONDS=2208988800UL,TEST_LOCAL_UTC_OFFSET_SECONDS=7200UL;
constexpr uint8_t MORNING_ALARM_HOUR=7,AFTERNOON_ALARM_HOUR=15,FILTER_SAMPLE_COUNT=4;
constexpr float LEVEL_TOLERANCE_PERCENT=10.0f,LEVEL4_DEPTH_FROM_TOP_MM=24.4f;
constexpr float LEVEL_SPACING_MM=16.0f,SENSOR_TOP_TO_TANK_BOTTOM_MM=76.0f;
constexpr uint32_t WATCHDOG_BREADCRUMB_MAGIC=0xA57E0000UL;
constexpr const char* SKETCH_IDENTITY="04_ha-ntp-rtc-alarms.ino - 4r1";

enum LiquidLevel{LEVEL_NO_LIQUID,LEVEL_1,LEVEL_2,LEVEL_3,LEVEL_4,LEVEL_UNKNOWN};
enum NtpSyncState{NTP_WAITING_FOR_WIFI,NTP_READY_TO_REQUEST,NTP_WAITING_FOR_RESPONSE,NTP_SYNCED};
enum LoopPhase:uint8_t{LOOP_PHASE_IDLE=0,LOOP_PHASE_SETUP,LOOP_PHASE_WIFI,LOOP_PHASE_OTA,
 LOOP_PHASE_MQTT_START,LOOP_PHASE_MQTT_LOOP,LOOP_PHASE_I2C_STARTUP,LOOP_PHASE_LIQUID,
 LOOP_PHASE_TCS_MEASUREMENT,LOOP_PHASE_TCS_STALE_MONITOR,LOOP_PHASE_TCS_RECOVERY,
 LOOP_PHASE_RTC,LOOP_PHASE_NTP,LOOP_PHASE_HA_PUBLISH,LOOP_PHASE_SERIAL_STATUS};
struct RetainedLoopPhaseWords{uint32_t word,inverseWord;};
volatile RetainedLoopPhaseWords retainedLoopPhaseWords __attribute__((section(".noinit")));
struct LevelDefinition{LiquidLevel level;const char* name;float nominalFrequencyHz;bool hasDepth;float depthFromTopMm;};
struct Classification{LiquidLevel level;const char* name;float nominalFrequencyHz,deviationPercent;bool withinTolerance,hasWaterHeight;float waterHeightMm;};
struct TcsReading{uint16_t red,green,blue,clear,colorTemperatureK,lux;float redPercent,greenPercent,bluePercent,chromaticityX,chromaticityY;uint8_t statusRegister;};

const LevelDefinition LEVEL_DEFINITIONS[]={
 {LEVEL_NO_LIQUID,"NO_LIQUID",20.0f,false,0.0f},
 {LEVEL_1,"LEVEL_1",50.0f,true,LEVEL4_DEPTH_FROM_TOP_MM+3.0f*LEVEL_SPACING_MM},
 {LEVEL_2,"LEVEL_2",100.0f,true,LEVEL4_DEPTH_FROM_TOP_MM+2.0f*LEVEL_SPACING_MM},
 {LEVEL_3,"LEVEL_3",200.0f,true,LEVEL4_DEPTH_FROM_TOP_MM+LEVEL_SPACING_MM},
 {LEVEL_4,"LEVEL_4",400.0f,true,LEVEL4_DEPTH_FROM_TOP_MM}};
constexpr uint8_t LEVEL_DEFINITION_COUNT=sizeof(LEVEL_DEFINITIONS)/sizeof(LEVEL_DEFINITIONS[0]);

WiFiClient wifiClient;WiFiUDP ntpUdp;HADevice device(AUTOTERRA_HA_UNIQUE_ID);
HAMqtt mqtt(wifiClient,device,HA_ENTITY_COUNT);
HASensorNumber uptimeSensor("uptime_seconds");
HASensor waterLevelSensor("water_level");
HASensorNumber waterLevelMmSensor("water_level_mm",HABaseDeviceType::PrecisionP1);
HASensorNumber waterFrequencySensor("water_level_frequency",HABaseDeviceType::PrecisionP1);
HABinarySensor waterLevelValidSensor("water_level_valid");
HASensorNumber lightRedPercentSensor("light_red_percent",HABaseDeviceType::PrecisionP1);
HASensorNumber lightGreenPercentSensor("light_green_percent",HABaseDeviceType::PrecisionP1);
HASensorNumber lightBluePercentSensor("light_blue_percent",HABaseDeviceType::PrecisionP1);
HASensorNumber lightChromaticityXSensor("light_chromaticity_x",HABaseDeviceType::PrecisionP3);
HASensorNumber lightChromaticityYSensor("light_chromaticity_y",HABaseDeviceType::PrecisionP3);
HASensor rtcStatusSensor("rtc_test_status"),rtcTimeSensor("rtc_time");
HASensorNumber lightColorTemperatureSensor("light_color_temperature"),lightLuxSensor("light_lux");
HABinarySensor lightSensorAvailableSensor("light_sensor_available");
HASensor sketchIdentitySensor("sketch_identity"),tcsStatusSensor("tcs_status");
HASensorNumber tcsI2cErrorCountSensor("tcs_i2c_error_count");
HABinarySensor rtcAvailableSensor("rtc_available");
HASensorNumber rtcI2cErrorCountSensor("rtc_i2c_error_count"),mqttRecoveryCountSensor("mqtt_recovery_count");
HASensor resetCauseSensor("reset_cause"),lastWatchdogPhaseSensor("last_watchdog_phase");

Adafruit_TCS34725 tcs(TCS34725_INTEGRATIONTIME_154MS,TCS34725_GAIN_1X);RTC_DS3231 rtc;
volatile uint32_t liquidPulseCount=0;
volatile bool tcsInterruptPending=false,rtcAlarmInterruptPending=false;
bool wifiModuleAvailable=true,mqttStarted=false,otaStarted=false,i2cInitialized=false,i2cSubsystemConfigured=false;
bool pendingUptimeRepublish=true,pendingSensorRepublish=true,pendingDiagnosticRepublish=true;
bool pendingRtcStatusPublish=true,pendingSketchIdentityPublish=true;
bool liquidInterruptAvailable=false,tcsInterruptAvailable=false,tcsAvailable=false,hasTcsReading=false;
bool rtcAvailable=false,rtcTimeValid=false,rtcInterruptAvailable=false,rtcAlarmsConfigured=false;
bool ntpUdpStarted=false,hasLiquidReading=false;
int lastWifiStatus=WL_IDLE_STATUS;NtpSyncState ntpSyncState=NTP_WAITING_FOR_WIFI;
uint8_t tcsConsecutiveFailures=0,ntpPacket[NTP_PACKET_SIZE]={};
uint32_t tcsI2cErrorCount=0,rtcI2cErrorCount=0,mqttRecoveryCount=0;
unsigned long lastWifiAttemptMs=0,mqttDisconnectedSinceMs=0,lastUptimePublishMs=0;
unsigned long lastSensorPublishMs=0,lastSerialStatusMs=0,liquidMeasurementStartedMs=0;
unsigned long lastLiquidPulseTotal=0,lastTcsReadingMs=0,lastTcsStaleCheckMs=0;
unsigned long lastTcsRecoveryMs=0,lastRtcRecoveryMs=0,allI2cUnavailableSinceMs=0;
unsigned long lastI2cBusRecoveryMs=0,lastI2cInitAttemptMs=0,ntpRequestStartedMs=0;
unsigned long lastNtpAttemptMs=0,lastSuccessfulNtpSyncMs=0;
uint32_t lastUptimeMillisTick=0;uint64_t uptimeMilliseconds=0;
DateTime morningAlarmTarget,afternoonAlarmTarget;
const char* rtcStatus="STARTING";const char* tcsStatus="STARTING";
const char* bootResetCause="BOOT_RESET";const char* lastWatchdogPhase="NOT_WATCHDOG_RESET";
float filterSamples[FILTER_SAMPLE_COUNT]={};uint8_t filterCount=0,filterIndex=0;
float latestRawFrequencyHz=0,latestFilteredFrequencyHz=0;
Classification latestClassification={LEVEL_UNKNOWN,"UNKNOWN",0,0,false,false,0};
TcsReading latestTcsReading={};

const char* optionalCredential(const char* v){return v&&strlen(v)?v:nullptr;}
void waitForWatchdogSync(){
#if defined(ARDUINO_ARCH_SAMD)
 while(WDT->STATUS.bit.SYNCBUSY){}
#endif
}
void enableWatchdog(){
#if defined(ARDUINO_ARCH_SAMD)
 GCLK->GENDIV.reg=GCLK_GENDIV_ID(2)|GCLK_GENDIV_DIV(5);while(GCLK->STATUS.bit.SYNCBUSY){}
 GCLK->GENCTRL.reg=GCLK_GENCTRL_ID(2)|GCLK_GENCTRL_SRC_OSCULP32K|GCLK_GENCTRL_DIVSEL|GCLK_GENCTRL_GENEN;
 while(GCLK->STATUS.bit.SYNCBUSY){}
 GCLK->CLKCTRL.reg=GCLK_CLKCTRL_ID_WDT|GCLK_CLKCTRL_GEN_GCLK2|GCLK_CLKCTRL_CLKEN;
 while(GCLK->STATUS.bit.SYNCBUSY){}
 WDT->CTRL.reg=0;waitForWatchdogSync();WDT->CONFIG.reg=WDT_CONFIG_PER_16K;waitForWatchdogSync();
 WDT->CTRL.reg=WDT_CTRL_ENABLE;waitForWatchdogSync();
#endif
}
void disableWatchdog(){
#if defined(ARDUINO_ARCH_SAMD)
 WDT->CTRL.reg&=~WDT_CTRL_ENABLE;waitForWatchdogSync();
#endif
}
void feedWatchdog(){
#if defined(ARDUINO_ARCH_SAMD)
 waitForWatchdogSync();WDT->CLEAR.reg=WDT_CLEAR_CLEAR_KEY;waitForWatchdogSync();
#endif
}
const char* loopPhaseName(uint8_t p){
 switch(p){
 case LOOP_PHASE_IDLE:return "IDLE";case LOOP_PHASE_SETUP:return "SETUP";
 case LOOP_PHASE_WIFI:return "WIFI";case LOOP_PHASE_OTA:return "OTA";
 case LOOP_PHASE_MQTT_START:return "MQTT_START";case LOOP_PHASE_MQTT_LOOP:return "MQTT_LOOP";
 case LOOP_PHASE_I2C_STARTUP:return "I2C_STARTUP";case LOOP_PHASE_LIQUID:return "LIQUID";
 case LOOP_PHASE_TCS_MEASUREMENT:return "TCS_MEASUREMENT";
 case LOOP_PHASE_TCS_STALE_MONITOR:return "TCS_STALE_MONITOR";
 case LOOP_PHASE_TCS_RECOVERY:return "TCS_RECOVERY";case LOOP_PHASE_RTC:return "RTC";
 case LOOP_PHASE_NTP:return "NTP";case LOOP_PHASE_HA_PUBLISH:return "HA_PUBLISH";
 case LOOP_PHASE_SERIAL_STATUS:return "SERIAL_STATUS";default:return "UNKNOWN_PHASE";}}
void setLoopPhase(LoopPhase p){uint8_t v=static_cast<uint8_t>(p);uint32_t w=WATCHDOG_BREADCRUMB_MAGIC|(static_cast<uint32_t>(v)<<8)|static_cast<uint8_t>(~v);retainedLoopPhaseWords.word=w;retainedLoopPhaseWords.inverseWord=~w;}
const char* decodeResetCause(){
#if defined(ARDUINO_ARCH_SAMD)
 uint8_t c=PM->RCAUSE.reg;if(c&PM_RCAUSE_WDT)return "BOOT_WATCHDOG_RESET";
 if(c&PM_RCAUSE_SYST)return "BOOT_SYSTEM_RESET";if(c&PM_RCAUSE_EXT)return "BOOT_EXTERNAL_RESET";
 if(c&PM_RCAUSE_BOD33||c&PM_RCAUSE_BOD12)return "BOOT_BROWNOUT_RESET";
 if(c&PM_RCAUSE_POR)return "BOOT_POWER_ON";
#endif
 return "BOOT_RESET";}
const char* decodeRetainedLoopPhase(bool wdt){if(!wdt)return "NOT_WATCHDOG_RESET";
 uint32_t w=retainedLoopPhaseWords.word;uint8_t v=(w>>8)&0xFF,inv=w&0xFF;
 if(retainedLoopPhaseWords.inverseWord!=~w||(w&0xFFFF0000UL)!=WATCHDOG_BREADCRUMB_MAGIC||static_cast<uint8_t>(~v)!=inv)return "INVALID_BREADCRUMB";
 return loopPhaseName(v);}
void configureSafePinStates(){
 digitalWrite(PIN_IR_SEND,LOW);pinMode(PIN_IR_SEND,OUTPUT);
 digitalWrite(PIN_TCS_LED,LOW);pinMode(PIN_TCS_LED,OUTPUT);
 digitalWrite(PIN_FAN_PWM,HIGH);pinMode(PIN_FAN_PWM,OUTPUT);
 digitalWrite(PIN_PUMP_RELAY,LOW);pinMode(PIN_PUMP_RELAY,OUTPUT);
 pinMode(PIN_RTC_32KHZ,INPUT_PULLUP);pinMode(PIN_RTC_INT,INPUT_PULLUP);pinMode(PIN_TCS_INT,INPUT_PULLUP);}
bool pinSupportsExternalInterrupt(uint8_t pin){EExt_Interrupts e=g_APinDescription[pin].ulExtInt;return e!=EXTERNAL_INT_NONE&&e!=EXTERNAL_INT_NMI;}
void liquidPulseIsr(){liquidPulseCount++;}void tcsDataReadyIsr(){tcsInterruptPending=true;}void rtcAlarmIsr(){rtcAlarmInterruptPending=true;}
uint32_t readPulseCount(){noInterrupts();uint32_t v=liquidPulseCount;interrupts();return v;}
bool tcsInterruptIsPending(){noInterrupts();bool v=tcsInterruptPending;interrupts();return v;}
void clearTcsInterruptPending(){noInterrupts();tcsInterruptPending=false;interrupts();}
bool consumeRtcAlarmInterrupt(){noInterrupts();bool v=rtcAlarmInterruptPending;rtcAlarmInterruptPending=false;interrupts();return v;}
void clearRtcAlarmInterruptPending(){noInterrupts();rtcAlarmInterruptPending=false;interrupts();}
void updateUptimeAccumulator(){uint32_t now=millis();uptimeMilliseconds+=static_cast<uint32_t>(now-lastUptimeMillisTick);lastUptimeMillisTick=now;}
void setRtcStatus(const char* s){if(strcmp(rtcStatus,s)==0)return;rtcStatus=s;pendingRtcStatusPublish=true;if(Serial){Serial.print(F("RTC,status="));Serial.println(s);}}
void setTcsStatus(const char* s){if(strcmp(tcsStatus,s)==0)return;tcsStatus=s;pendingDiagnosticRepublish=true;if(Serial){Serial.print(F("TCS,status="));Serial.println(s);}}
const char* wireErrorDetail(uint8_t c){switch(c){case 1:return "DATA_TOO_LONG";case 2:return "ADDRESS_NACK";case 3:return "DATA_NACK";case 4:return "OTHER";case 5:return "TIMEOUT";default:return "UNKNOWN";}}
void recordTcsI2cError(const char* op,const char* d){tcsI2cErrorCount++;pendingDiagnosticRepublish=true;setTcsStatus(strcmp(d,"ADDRESS_NACK")==0?"ADDRESS_MISSING":"TRANSPORT_ERROR");if(Serial){Serial.print(F("TCS,I2C_ERROR,operation="));Serial.print(op);Serial.print(F(",detail="));Serial.println(d);}}
void recordRtcI2cError(const char* op,const char* d){rtcI2cErrorCount++;pendingDiagnosticRepublish=true;if(Serial){Serial.print(F("RTC,I2C_ERROR,operation="));Serial.print(op);Serial.print(F(",detail="));Serial.println(d);}}
void recordDeviceError(bool isTcs,const char* op,const char* d){if(isTcs)recordTcsI2cError(op,d);else recordRtcI2cError(op,d);}
bool recoverAndStartI2cBus(){
 if(i2cInitialized){Wire.end();i2cInitialized=false;}
 detachInterrupt(PIN_TCS_INT);detachInterrupt(PIN_RTC_INT);tcsInterruptAvailable=rtcInterruptAvailable=false;
 clearTcsInterruptPending();clearRtcAlarmInterruptPending();
 pinMode(PIN_I2C_SDA,INPUT_PULLUP);pinMode(PIN_I2C_SCL,INPUT_PULLUP);delayMicroseconds(10);
 if(digitalRead(PIN_I2C_SCL)==LOW)return false;
 for(uint8_t p=0;p<9&&digitalRead(PIN_I2C_SDA)==LOW;p++){pinMode(PIN_I2C_SCL,OUTPUT);digitalWrite(PIN_I2C_SCL,LOW);delayMicroseconds(5);pinMode(PIN_I2C_SCL,INPUT_PULLUP);delayMicroseconds(5);}
 pinMode(PIN_I2C_SDA,OUTPUT);digitalWrite(PIN_I2C_SDA,LOW);delayMicroseconds(5);
 pinMode(PIN_I2C_SCL,INPUT_PULLUP);delayMicroseconds(5);pinMode(PIN_I2C_SDA,INPUT_PULLUP);delayMicroseconds(10);
 if(digitalRead(PIN_I2C_SDA)==LOW||digitalRead(PIN_I2C_SCL)==LOW)return false;
 Wire.begin();i2cInitialized=true;return true;}
bool readDeviceRegisters(uint8_t address,uint8_t start,uint8_t* data,size_t length,bool isTcs,const char* op){
 if(!i2cInitialized||!data||!length||length>UINT8_MAX){recordDeviceError(isTcs,op,"INVALID_READ");return false;}
 Wire.beginTransmission(address);if(Wire.write(start)!=1){Wire.endTransmission(true);recordDeviceError(isTcs,op,"REGISTER_POINTER_WRITE_FAILED");return false;}
 uint8_t result=Wire.endTransmission(false);if(result){recordDeviceError(isTcs,op,wireErrorDetail(result));return false;}
 size_t got=Wire.requestFrom(address,static_cast<uint8_t>(length),static_cast<uint8_t>(true));
 if(got!=length){while(Wire.available())Wire.read();recordDeviceError(isTcs,op,"READ_SHORT");return false;}
 for(size_t i=0;i<length;i++){if(!Wire.available()){recordDeviceError(isTcs,op,"READ_EMPTY");return false;}data[i]=static_cast<uint8_t>(Wire.read());}
 return true;}
bool writeDeviceRegister(uint8_t address,uint8_t reg,uint8_t value,bool isTcs,const char* op){
 if(!i2cInitialized){recordDeviceError(isTcs,op,"BUS_NOT_STARTED");return false;}
 Wire.beginTransmission(address);if(Wire.write(reg)!=1||Wire.write(value)!=1){Wire.endTransmission(true);recordDeviceError(isTcs,op,"REGISTER_WRITE_FAILED");return false;}
 uint8_t result=Wire.endTransmission(true);if(result){recordDeviceError(isTcs,op,wireErrorDetail(result));return false;}return true;}
bool readTcsRegisters(uint8_t start,uint8_t* data,size_t length,const char* op){uint8_t cmd=TCS34725_COMMAND_BIT|start;if(length>1)cmd|=TCS_COMMAND_AUTO_INCREMENT;return readDeviceRegisters(I2C_ADDRESS_TCS34725,cmd,data,length,true,op);}
bool readTcsRegister(uint8_t reg,uint8_t& value,const char* op){return readTcsRegisters(reg,&value,1,op);}
bool writeTcsRegister(uint8_t reg,uint8_t value,const char* op){return writeDeviceRegister(I2C_ADDRESS_TCS34725,TCS34725_COMMAND_BIT|reg,value,true,op);}
bool clearTcsInterruptChecked(const char* op){
 if(!i2cInitialized){recordTcsI2cError(op,"BUS_NOT_STARTED");return false;}
 Wire.beginTransmission(I2C_ADDRESS_TCS34725);if(Wire.write(TCS34725_COMMAND_BIT|TCS_COMMAND_CLEAR_INTERRUPT)!=1){Wire.endTransmission(true);recordTcsI2cError(op,"COMMAND_WRITE_FAILED");return false;}
 uint8_t result=Wire.endTransmission(true);if(result){recordTcsI2cError(op,wireErrorDetail(result));return false;}return true;}
bool readRtcRegisters(uint8_t start,uint8_t* data,size_t length,const char* op){return readDeviceRegisters(I2C_ADDRESS_RTC,start,data,length,false,op);}
uint8_t bcdToBinary(uint8_t v){return v-6*(v>>4);}
bool readRtcDateTime(DateTime& value,const char* op){
 uint8_t r[7]={};if(!readRtcRegisters(0,r,sizeof(r),op))return false;uint8_t hour;
 if(r[2]&0x40){hour=bcdToBinary(r[2]&0x1F);bool pm=r[2]&0x20;if(hour==12)hour=0;if(pm)hour+=12;}else hour=bcdToBinary(r[2]&0x3F);
 DateTime candidate(bcdToBinary(r[6])+2000U,bcdToBinary(r[5]&0x7F),bcdToBinary(r[4]&0x3F),hour,bcdToBinary(r[1]&0x7F),bcdToBinary(r[0]&0x7F));
 if(!candidate.isValid()||candidate.hour()>23||candidate.minute()>59||candidate.second()>59){recordRtcI2cError(op,"INVALID_DATE_TIME");return false;}
 value=candidate;return true;}
bool readRtcStatusRegister(uint8_t& value,const char* op){return readRtcRegisters(0x0F,&value,1,op);}
void stopNtpUdp();
void setTcsAvailable(bool available){if(tcsAvailable==available)return;tcsAvailable=available;if(!available){detachInterrupt(PIN_TCS_INT);tcsInterruptAvailable=false;clearTcsInterruptPending();hasTcsReading=false;}pendingSensorRepublish=pendingDiagnosticRepublish=true;}
void setRtcAvailable(bool available,const char* status){rtcAvailable=available;if(!available){detachInterrupt(PIN_RTC_INT);rtcInterruptAvailable=false;rtcAlarmsConfigured=rtcTimeValid=false;clearRtcAlarmInterruptPending();stopNtpUdp();}setRtcStatus(status);pendingSensorRepublish=pendingDiagnosticRepublish=true;}
float absoluteFloat(float v){return v<0?-v:v;}float clampToZero(float v){return v<0?0:v;}
float deviationPercent(float measured,float nominal){return nominal<=0?0:((measured-nominal)*100.0f)/nominal;}
void addFilterSample(float f){filterSamples[filterIndex]=f;filterIndex=(filterIndex+1)%FILTER_SAMPLE_COUNT;if(filterCount<FILTER_SAMPLE_COUNT)filterCount++;}
float filteredFrequencyHz(){if(!filterCount)return 0;float sum=0;for(uint8_t i=0;i<filterCount;i++)sum+=filterSamples[i];return sum/filterCount;}
Classification classifyFrequency(float frequency){
 const LevelDefinition* best=&LEVEL_DEFINITIONS[0];float bestDeviation=absoluteFloat(deviationPercent(frequency,best->nominalFrequencyHz));
 for(uint8_t i=1;i<LEVEL_DEFINITION_COUNT;i++){float d=absoluteFloat(deviationPercent(frequency,LEVEL_DEFINITIONS[i].nominalFrequencyHz));if(d<bestDeviation){best=&LEVEL_DEFINITIONS[i];bestDeviation=d;}}
 Classification out;out.level=bestDeviation<=LEVEL_TOLERANCE_PERCENT?best->level:LEVEL_UNKNOWN;out.name=out.level==LEVEL_UNKNOWN?"UNKNOWN":best->name;
 out.nominalFrequencyHz=best->nominalFrequencyHz;out.deviationPercent=deviationPercent(frequency,best->nominalFrequencyHz);
 out.withinTolerance=out.level!=LEVEL_UNKNOWN;out.hasWaterHeight=false;out.waterHeightMm=0;
 if(out.withinTolerance){out.hasWaterHeight=true;if(best->level!=LEVEL_NO_LIQUID&&best->hasDepth)out.waterHeightMm=clampToZero(SENSOR_TOP_TO_TANK_BOTTOM_MM-best->depthFromTopMm);}return out;}
void calculateTcsColorMetrics(TcsReading& r){
 uint32_t rgb=static_cast<uint32_t>(r.red)+r.green+r.blue;r.redPercent=rgb?100.0f*r.red/rgb:0;r.greenPercent=rgb?100.0f*r.green/rgb:0;r.bluePercent=rgb?100.0f*r.blue/rgb:0;
 float X=-0.14282f*r.red+1.54924f*r.green-0.95641f*r.blue,Y=-0.32466f*r.red+1.57837f*r.green-0.73191f*r.blue,Z=-0.68202f*r.red+0.77073f*r.green+0.56332f*r.blue,sum=X+Y+Z;
 r.chromaticityX=r.chromaticityY=0;if(sum>0){float x=X/sum,y=Y/sum;if(x>=0&&x<=1&&y>=0&&y<=1&&x+y<=1){r.chromaticityX=x;r.chromaticityY=y;}}}
bool readTcsAtomicSample(TcsReading& r){uint8_t d[9]={};if(!readTcsRegisters(TCS34725_STATUS,d,sizeof(d),"SAMPLE_READ"))return false;r.statusRegister=d[0];r.clear=d[1]|(static_cast<uint16_t>(d[2])<<8);r.red=d[3]|(static_cast<uint16_t>(d[4])<<8);r.green=d[5]|(static_cast<uint16_t>(d[6])<<8);r.blue=d[7]|(static_cast<uint16_t>(d[8])<<8);return true;}
void recordTcsCycleFailure(const char* s){if(strcmp(tcsStatus,"ADDRESS_MISSING")&&strcmp(tcsStatus,"TRANSPORT_ERROR"))setTcsStatus(s);if(tcsConsecutiveFailures<UINT8_MAX)tcsConsecutiveFailures++;if(tcsConsecutiveFailures>=TCS_FAILURE_CONFIRMATIONS){setTcsStatus("FAILURE_CONFIRMED");setTcsAvailable(false);}}
void printTwoDigits(uint8_t v){if(v<10)Serial.print('0');Serial.print(v);}
void printRtcDateTime(const DateTime& v){Serial.print(v.year());Serial.print('-');printTwoDigits(v.month());Serial.print('-');printTwoDigits(v.day());Serial.print(' ');printTwoDigits(v.hour());Serial.print(':');printTwoDigits(v.minute());Serial.print(':');printTwoDigits(v.second());}
DateTime utcToTestLocal(uint32_t utc){return DateTime(utc+TEST_LOCAL_UTC_OFFSET_SECONDS);}
DateTime nextDailyAlarm(const DateTime& now,uint8_t hour){DateTime target(now.year(),now.month(),now.day(),hour,0,0);if(target.unixtime()<=now.unixtime())target=DateTime(target.unixtime()+SECONDS_PER_DAY);return target;}
bool clearRtcAlarmFlagsChecked(const char* op){
 rtc.clearAlarm(1);rtc.clearAlarm(2);uint8_t status=0;
 if(!readRtcStatusRegister(status,op)||(status&3)){recordRtcI2cError(op,"ALARM_CLEAR_VERIFY_FAILED");return false;}return true;}
bool configureDailyAlarms(){
 if(!rtcAvailable||!rtcTimeValid){rtcAlarmsConfigured=false;return false;}
 DateTime now;if(!readRtcDateTime(now,"ALARM_TIME_READ")){setRtcAvailable(false,"RTC_TIME_READ_FAILED");return false;}
 rtc.disableAlarm(1);rtc.disableAlarm(2);rtc.writeSqwPinMode(DS3231_OFF);
 if(!clearRtcAlarmFlagsChecked("ALARM_PREPARE")){rtcAlarmsConfigured=false;return false;}
 morningAlarmTarget=nextDailyAlarm(now,MORNING_ALARM_HOUR);afternoonAlarmTarget=nextDailyAlarm(now,AFTERNOON_ALARM_HOUR);
 bool morningOk=rtc.setAlarm1(morningAlarmTarget,DS3231_A1_Date),afternoonOk=rtc.setAlarm2(afternoonAlarmTarget,DS3231_A2_Date);
 uint8_t control=0,status=0;bool verified=readRtcRegisters(0x0E,&control,1,"ALARM_CONTROL_VERIFY")&&readRtcStatusRegister(status,"ALARM_STATUS_VERIFY")&&(control&7)==7&&!(status&3);
 rtcAlarmsConfigured=morningOk&&afternoonOk&&verified;
 if(!rtcAlarmsConfigured){rtc.disableAlarm(1);rtc.disableAlarm(2);clearRtcAlarmFlagsChecked("ALARM_FAILURE_CLEAR");setRtcStatus("ALARM_SETUP_FAILED");}
 else clearRtcAlarmInterruptPending();return rtcAlarmsConfigured;}
void printAlarmTargets(){if(!Serial||!rtcAlarmsConfigured)return;Serial.print(F("RTC Alarm1 07:00 target: "));printRtcDateTime(morningAlarmTarget);Serial.println();Serial.print(F("RTC Alarm2 15:00 target: "));printRtcDateTime(afternoonAlarmTarget);Serial.println();}
bool configureTcsSensor(){
 detachInterrupt(PIN_TCS_INT);tcsInterruptAvailable=false;clearTcsInterruptPending();digitalWrite(PIN_TCS_LED,LOW);pinMode(PIN_TCS_INT,INPUT_PULLUP);
 uint8_t id=0;bool idRead=readTcsRegister(TCS34725_ID,id,"CONFIG_ID");
 bool idOk=idRead&&(id==0x44||id==0x4D||id==0x10);bool ok=idOk&&tcs.begin(I2C_ADDRESS_TCS34725,&Wire);
 if(!idRead){}
 else if(!idOk){recordTcsI2cError("CONFIG_ID","UNEXPECTED_DEVICE_ID");setTcsStatus("DEVICE_ID_INVALID");}
 else if(!ok){recordTcsI2cError("CONFIG_BEGIN","DEVICE_BEGIN_FAILED");setTcsStatus("BEGIN_FAILED");}
 else if(!pinSupportsExternalInterrupt(PIN_TCS_INT)){setTcsStatus("INTERRUPT_PIN_UNAVAILABLE");ok=false;}
 uint8_t enable=0;
 if(ok&&!writeTcsRegister(TCS34725_PERS,TCS34725_PERS_NONE,"CONFIG_PERS"))ok=false;
 if(ok&&!readTcsRegister(TCS34725_ENABLE,enable,"CONFIG_ENABLE_READ"))ok=false;
 if(ok&&!writeTcsRegister(TCS34725_ENABLE,enable|TCS34725_ENABLE_AIEN,"CONFIG_ENABLE_WRITE"))ok=false;
 if(ok&&!clearTcsInterruptChecked("CONFIG_CLEAR"))ok=false;
 if(ok){attachInterrupt(PIN_TCS_INT,tcsDataReadyIsr,FALLING);tcsInterruptAvailable=true;tcsConsecutiveFailures=0;lastTcsReadingMs=lastTcsStaleCheckMs=millis();setTcsStatus("OK");}
 else if(strcmp(tcsStatus,"ADDRESS_OR_ID_READ_FAILED")&&strcmp(tcsStatus,"DEVICE_ID_INVALID")&&strcmp(tcsStatus,"BEGIN_FAILED")&&strcmp(tcsStatus,"INTERRUPT_PIN_UNAVAILABLE")&&strcmp(tcsStatus,"ADDRESS_MISSING")&&strcmp(tcsStatus,"TRANSPORT_ERROR"))setTcsStatus("REGISTER_OR_CLEAR_FAILED");
 setTcsAvailable(ok&&tcsInterruptAvailable);return tcsAvailable;}
bool configureRtcSensor(){
 detachInterrupt(PIN_RTC_INT);rtcInterruptAvailable=false;rtcAlarmsConfigured=false;
 clearRtcAlarmInterruptPending();pinMode(PIN_RTC_INT,INPUT_PULLUP);
 uint8_t status=0;bool begun=rtc.begin(&Wire);
 if(!begun){recordRtcI2cError("CONFIG_BEGIN","ADDRESS_NACK");setRtcAvailable(false,"RTC_ADDRESS_MISSING");return false;}
 if(!readRtcStatusRegister(status,"CONFIG_STATUS_READ")){setRtcAvailable(false,"RTC_REGISTER_OR_TRANSPORT_FAILED");return false;}
 if(!pinSupportsExternalInterrupt(PIN_RTC_INT)){setRtcAvailable(false,"RTC_INTERRUPT_UNAVAILABLE");return false;}
 rtcAvailable=true;rtcTimeValid=!(status&0x80);
 if(rtcTimeValid){DateTime now;if(!readRtcDateTime(now,"CONFIG_TIME_READ"))rtcTimeValid=false;}
 attachInterrupt(PIN_RTC_INT,rtcAlarmIsr,FALLING);rtcInterruptAvailable=true;pendingDiagnosticRepublish=true;
 if(!rtcTimeValid){rtc.disableAlarm(1);rtc.disableAlarm(2);clearRtcAlarmFlagsChecked("INVALID_TIME_ALARM_CLEAR");ntpSyncState=NTP_WAITING_FOR_WIFI;setRtcStatus("RTC_TIME_INVALID_WAITING_FOR_NTP");return true;}
 if(!configureDailyAlarms()){setRtcStatus("ALARM_SETUP_FAILED");return true;}
 ntpSyncState=NTP_WAITING_FOR_WIFI;setRtcStatus("WAITING_FOR_ALARMS_NTP_PENDING");printAlarmTargets();return true;}
bool restartI2cSubsystem(const char* reason){
 setTcsStatus(reason);setRtcStatus(reason);setTcsAvailable(false);setRtcAvailable(false,reason);i2cSubsystemConfigured=false;
 if(!recoverAndStartI2cBus()){tcsI2cErrorCount++;rtcI2cErrorCount++;pendingDiagnosticRepublish=true;setTcsStatus("I2C_BUS_STUCK");setRtcStatus("I2C_BUS_STUCK");return false;}
 bool tcsOk=configureTcsSensor(),rtcOk=configureRtcSensor();i2cSubsystemConfigured=true;if(tcsOk||rtcOk)allI2cUnavailableSinceMs=0;return true;}
void stopNtpUdp(){if(ntpUdpStarted){ntpUdp.stop();ntpUdpStarted=false;}}
bool sendNtpRequest(){
 if(!ntpUdpStarted){ntpUdpStarted=ntpUdp.begin(NTP_LOCAL_PORT)==1;if(!ntpUdpStarted)return false;}
 while(ntpUdp.parsePacket()>0)while(ntpUdp.available())ntpUdp.read();
 memset(ntpPacket,0,sizeof(ntpPacket));ntpPacket[0]=0b00100011;ntpPacket[2]=6;ntpPacket[3]=0xEC;
 ntpPacket[12]=49;ntpPacket[13]=0x4E;ntpPacket[14]=49;ntpPacket[15]=52;
 if(ntpUdp.beginPacket(AUTOTERRA_NTP_SERVER,NTP_SERVER_PORT)!=1)return false;
 if(ntpUdp.write(ntpPacket,sizeof(ntpPacket))!=sizeof(ntpPacket)){ntpUdp.endPacket();return false;}
 if(ntpUdp.endPacket()!=1)return false;ntpRequestStartedMs=lastNtpAttemptMs=millis();
 ntpSyncState=NTP_WAITING_FOR_RESPONSE;setRtcStatus("NTP_REQUEST_SENT");return true;}
bool readNtpResponse(uint32_t& utcEpoch){
 if(ntpUdp.parsePacket()<NTP_PACKET_SIZE)return false;if(ntpUdp.read(ntpPacket,sizeof(ntpPacket))<NTP_PACKET_SIZE)return false;
 uint8_t leap=ntpPacket[0]>>6,mode=ntpPacket[0]&7,stratum=ntpPacket[1];
 uint32_t seconds=(static_cast<uint32_t>(ntpPacket[40])<<24)|(static_cast<uint32_t>(ntpPacket[41])<<16)|(static_cast<uint32_t>(ntpPacket[42])<<8)|ntpPacket[43];
 if(leap==3||(mode!=4&&mode!=5)||!stratum||stratum>15||seconds<=NTP_TO_UNIX_EPOCH_SECONDS)return false;
 utcEpoch=seconds-NTP_TO_UNIX_EPOCH_SECONDS;return utcEpoch>=1577836800UL;}
void updateNtpSync(){
 if(!rtcAvailable||!rtcInterruptAvailable)return;unsigned long now=millis();
 if(ntpSyncState==NTP_SYNCED){if(now-lastSuccessfulNtpSyncMs<NTP_RESYNC_INTERVAL_MS)return;ntpSyncState=NTP_READY_TO_REQUEST;lastNtpAttemptMs=now-NTP_RETRY_INTERVAL_MS;}
 if(WiFi.status()!=WL_CONNECTED){if(ntpSyncState==NTP_WAITING_FOR_RESPONSE)stopNtpUdp();ntpSyncState=NTP_WAITING_FOR_WIFI;setRtcStatus(rtcTimeValid&&rtcAlarmsConfigured?"WAITING_FOR_ALARMS_OFFLINE":"RTC_TIME_INVALID_WAITING_FOR_NTP");return;}
 if(ntpSyncState==NTP_WAITING_FOR_WIFI){ntpSyncState=NTP_READY_TO_REQUEST;lastNtpAttemptMs=now-NTP_RETRY_INTERVAL_MS;}
 if(ntpSyncState==NTP_READY_TO_REQUEST&&now-lastNtpAttemptMs>=NTP_RETRY_INTERVAL_MS){lastNtpAttemptMs=now;if(!sendNtpRequest()){stopNtpUdp();setRtcStatus("NTP_REQUEST_FAILED");}return;}
 if(ntpSyncState!=NTP_WAITING_FOR_RESPONSE)return;uint32_t utc=0;
 if(readNtpResponse(utc)){
  DateTime target=utcToTestLocal(utc);rtc.adjust(target);DateTime confirmed;uint8_t status=0;int32_t difference=0;
  bool readOk=readRtcDateTime(confirmed,"NTP_VERIFY_TIME");if(readOk)difference=static_cast<int32_t>(confirmed.unixtime()-target.unixtime());
  bool verified=readOk&&readRtcStatusRegister(status,"NTP_VERIFY_STATUS")&&!(status&0x80)&&difference>=-2&&difference<=2;
  if(!verified){stopNtpUdp();rtcTimeValid=false;rtcAlarmsConfigured=false;setRtcStatus("NTP_RTC_VERIFY_FAILED");ntpSyncState=NTP_READY_TO_REQUEST;return;}
  rtcTimeValid=true;lastSuccessfulNtpSyncMs=now;stopNtpUdp();
  if(!configureDailyAlarms()){ntpSyncState=NTP_READY_TO_REQUEST;setRtcStatus("ALARM_SETUP_FAILED");return;}
  ntpSyncState=NTP_SYNCED;setRtcStatus("WAITING_FOR_ALARMS");
  if(Serial){Serial.print(F("NTP synchronized RTC to fixed UTC+02:00: "));printRtcDateTime(confirmed);Serial.println();printAlarmTargets();}return;}
 if(now-ntpRequestStartedMs>=NTP_REQUEST_TIMEOUT_MS){stopNtpUdp();ntpSyncState=NTP_READY_TO_REQUEST;lastNtpAttemptMs=now;setRtcStatus(rtcTimeValid&&rtcAlarmsConfigured?"NTP_TIMEOUT_ALARMS_ACTIVE":"NTP_TIMEOUT");}}
void printWifiStatus(){Serial.print(F("WiFi status="));Serial.print(WiFi.status());Serial.print(F(", ip="));Serial.print(WiFi.localIP());Serial.print(F(", rssi="));Serial.print(WiFi.RSSI());Serial.println(F(" dBm"));}
void beginWifiAttempt(unsigned long now){if(!wifiModuleAvailable)return;lastWifiAttemptMs=now;if(Serial){Serial.print(F("Starting WiFi connection attempt for SSID: "));Serial.println(AUTOTERRA_WIFI_SSID);}WiFi.begin(AUTOTERRA_WIFI_SSID,AUTOTERRA_WIFI_PASSWORD);}
void updateWifi(){if(!wifiModuleAvailable)return;unsigned long now=millis();int status=WiFi.status();if(status!=lastWifiStatus){lastWifiStatus=status;if(Serial){Serial.print(F("WiFi status changed: "));Serial.println(status);if(status==WL_CONNECTED)printWifiStatus();}}if(status!=WL_CONNECTED&&(!lastWifiAttemptMs||now-lastWifiAttemptMs>=AUTOTERRA_WIFI_RECONNECT_INTERVAL_MS))beginWifiAttempt(now);}
void onMqttConnected(){device.setAvailability(true);mqttDisconnectedSinceMs=0;pendingUptimeRepublish=pendingSensorRepublish=pendingDiagnosticRepublish=true;pendingRtcStatusPublish=pendingSketchIdentityPublish=true;if(Serial)Serial.println(F("MQTT connected; queued state-only republish."));}
void onMqttDisconnected(){if(Serial)Serial.println(F("MQTT disconnected."));}
void onMqttStateChanged(HAMqtt::ConnectionState state){if(Serial){Serial.print(F("MQTT state changed: "));Serial.println(static_cast<int>(state));}}
void ensureMqttStarted(){if(mqttStarted||WiFi.status()!=WL_CONNECTED)return;mqttStarted=mqtt.begin(AUTOTERRA_MQTT_HOST,AUTOTERRA_MQTT_PORT,optionalCredential(AUTOTERRA_MQTT_USERNAME),optionalCredential(AUTOTERRA_MQTT_PASSWORD));if(mqttStarted&&!mqtt.isConnected())mqttDisconnectedSinceMs=millis();if(Serial){Serial.print(F("MQTT begin: "));Serial.println(mqttStarted?F("ok"):F("failed"));}}
void hardRecoverMqtt(){mqtt.disconnect();wifiClient.stop();mqttStarted=false;mqttDisconnectedSinceMs=0;mqttRecoveryCount++;pendingDiagnosticRepublish=pendingSensorRepublish=true;if(Serial)Serial.println(F("MQTT hard reinitialization after 60 seconds disconnected."));}
void updateMqtt(){if(WiFi.status()!=WL_CONNECTED){mqttDisconnectedSinceMs=0;return;}if(!mqttStarted)return;mqtt.loop();if(mqtt.isConnected()){mqttDisconnectedSinceMs=0;return;}unsigned long now=millis();if(!mqttDisconnectedSinceMs)mqttDisconnectedSinceMs=now;else if(now-mqttDisconnectedSinceMs>=MQTT_HARD_RECOVERY_MS)hardRecoverMqtt();}
void onOtaStart(){disableWatchdog();}void onOtaError(int code,const char* message){(void)code;(void)message;enableWatchdog();feedWatchdog();}void beforeOtaApply(){disableWatchdog();}
void ensureOtaStarted(){if(otaStarted||WiFi.status()!=WL_CONNECTED)return;ArduinoOTA.onStart(onOtaStart);ArduinoOTA.onError(onOtaError);ArduinoOTA.beforeApply(beforeOtaApply);ArduinoOTA.begin(WiFi.localIP(),AUTOTERRA_OTA_HOSTNAME,AUTOTERRA_OTA_PASSWORD,InternalStorage);otaStarted=true;if(Serial){Serial.print(F("ArduinoOTA ready as "));Serial.print(AUTOTERRA_OTA_HOSTNAME);Serial.print(F(" at "));Serial.println(WiFi.localIP());}}
void updateOta(){if(otaStarted&&WiFi.status()!=WL_CONNECTED){ArduinoOTA.end();otaStarted=false;if(Serial)Serial.println(F("ArduinoOTA stopped because WiFi disconnected."));return;}ensureOtaStarted();if(otaStarted)ArduinoOTA.poll();}
bool configureLiquidSensor(){pinMode(PIN_LIQUID_SENSOR,INPUT_PULLUP);if(!pinSupportsExternalInterrupt(PIN_LIQUID_SENSOR))return false;attachInterrupt(PIN_LIQUID_SENSOR,liquidPulseIsr,FALLING);liquidMeasurementStartedMs=millis();lastLiquidPulseTotal=readPulseCount();return true;}
void updateLiquidSensor(){if(!liquidInterruptAvailable)return;unsigned long now=millis(),elapsed=now-liquidMeasurementStartedMs;if(elapsed<LIQUID_MEASUREMENT_WINDOW_MS)return;uint32_t total=readPulseCount(),pulses=total-lastLiquidPulseTotal;latestRawFrequencyHz=static_cast<float>(pulses)/(static_cast<float>(elapsed)/1000.0f);addFilterSample(latestRawFrequencyHz);latestFilteredFrequencyHz=filteredFrequencyHz();latestClassification=classifyFrequency(latestRawFrequencyHz);hasLiquidReading=true;liquidMeasurementStartedMs=now;lastLiquidPulseTotal=total;}
void updateTcsMeasurement(){
 if(!i2cInitialized||!tcsAvailable||!tcsInterruptAvailable||!tcsInterruptIsPending())return;
 clearTcsInterruptPending();TcsReading reading=latestTcsReading;
 if(!readTcsAtomicSample(reading)){clearTcsInterruptChecked("FAILED_SAMPLE_CLEAR");recordTcsCycleFailure("SAMPLE_READ_FAILED");return;}
 bool aint=reading.statusRegister&TCS34725_STATUS_AINT,avalid=reading.statusRegister&TCS34725_STATUS_AVALID;
 if(!aint||!avalid){bool cleared=clearTcsInterruptChecked("REJECTED_SAMPLE_CLEAR");if(!cleared)recordTcsCycleFailure("INTERRUPT_CLEAR_FAILED");else if(!aint&&!avalid)recordTcsCycleFailure("AINT_AVALID_MISSING");else if(!aint)recordTcsCycleFailure("AINT_MISSING");else recordTcsCycleFailure("AVALID_MISSING");return;}
 if(!clearTcsInterruptChecked("SAMPLE_CLEAR")){recordTcsCycleFailure("INTERRUPT_CLEAR_FAILED");return;}
 calculateTcsColorMetrics(reading);reading.colorTemperatureK=tcs.calculateColorTemperature_dn40(reading.red,reading.green,reading.blue,reading.clear);reading.lux=tcs.calculateLux(reading.red,reading.green,reading.blue);
 latestTcsReading=reading;hasTcsReading=true;tcsConsecutiveFailures=0;lastTcsReadingMs=lastTcsStaleCheckMs=millis();setTcsStatus(reading.clear>=TCS_SATURATION_CLEAR?"SATURATED":"OK");}
void updateTcsStaleMonitor(){if(!i2cInitialized||!tcsAvailable||!tcsInterruptAvailable)return;unsigned long now=millis();if(now-lastTcsReadingMs<TCS_STALE_WINDOW_MS||now-lastTcsStaleCheckMs<TCS_STALE_WINDOW_MS)return;lastTcsStaleCheckMs=now;uint8_t status=0;if(!readTcsRegister(TCS34725_STATUS,status,"STALE_STATUS_READ")){recordTcsCycleFailure("STALE_REGISTER_READ_FAILED");return;}if((status&TCS34725_STATUS_AINT)&&(status&TCS34725_STATUS_AVALID)){noInterrupts();tcsInterruptPending=true;interrupts();setTcsStatus("LATCHED_INTERRUPT_RECOVERED");}else recordTcsCycleFailure("DATA_STALE");}
void updateRtcAlarms(){if(!rtcAvailable||!rtcInterruptAvailable||!rtcAlarmsConfigured||!consumeRtcAlarmInterrupt())return;uint8_t status=0;if(!readRtcStatusRegister(status,"ALARM_INTERRUPT_STATUS")){setRtcAvailable(false,"RTC_ALARM_REGISTER_FAILED");return;}bool morning=status&1,afternoon=status&2;if(!morning&&!afternoon){if(Serial)Serial.println(F("RTC,interrupt_without_alarm_flag=1"));return;}if(!clearRtcAlarmFlagsChecked("ALARM_INTERRUPT_CLEAR")){setRtcAvailable(false,"RTC_ALARM_CLEAR_FAILED");return;}const char* alarmStatus=morning&&afternoon?"Alarm 07:00 + 15:00":morning?"Alarm 07:00":"Alarm 15:00";if(!configureDailyAlarms()){setRtcStatus("ALARM_REARM_FAILED");return;}setRtcStatus(alarmStatus);printAlarmTargets();}
void updateI2cInitialization(){if(i2cInitialized&&i2cSubsystemConfigured)return;unsigned long now=millis();if(now<I2C_STARTUP_GRACE_MS||(lastI2cInitAttemptMs&&now-lastI2cInitAttemptMs<I2C_STARTUP_RETRY_MS))return;lastI2cInitAttemptMs=now;restartI2cSubsystem("I2C_INITIALIZING");}
void updateTcsRecovery(){if(!i2cInitialized||tcsAvailable)return;unsigned long now=millis();if(now-lastTcsRecoveryMs<DEVICE_RECOVERY_INTERVAL_MS)return;lastTcsRecoveryMs=now;setTcsStatus("RECOVERY");configureTcsSensor();}
void updateRtcRecovery(){if(!i2cInitialized||rtcAvailable)return;unsigned long now=millis();if(now-lastRtcRecoveryMs<DEVICE_RECOVERY_INTERVAL_MS)return;lastRtcRecoveryMs=now;setRtcStatus("RTC_RECOVERY");configureRtcSensor();}
void updateI2cRuntimeRecovery(){if(!i2cInitialized||!i2cSubsystemConfigured)return;unsigned long now=millis();if(tcsAvailable||rtcAvailable){allI2cUnavailableSinceMs=0;return;}if(!allI2cUnavailableSinceMs){allI2cUnavailableSinceMs=now;return;}if(now-allI2cUnavailableSinceMs<I2C_ALL_UNAVAILABLE_RECOVERY_MS||now-lastI2cBusRecoveryMs<I2C_STARTUP_RETRY_MS)return;lastI2cBusRecoveryMs=lastI2cInitAttemptMs=now;restartI2cSubsystem("I2C_BUS_RECOVERY");}
void publishUptime(bool force){uint64_t seconds=uptimeMilliseconds/1000ULL;uptimeSensor.setValue(seconds>UINT32_MAX?UINT32_MAX:static_cast<uint32_t>(seconds),force);}
void publishRtcStatus(){if(pendingRtcStatusPublish&&mqtt.isConnected()&&rtcStatusSensor.setValue(rtcStatus))pendingRtcStatusPublish=false;}
void publishSensorValues(bool force){
 waterLevelValidSensor.setState(hasLiquidReading&&latestClassification.withinTolerance,force);
 lightSensorAvailableSensor.setState(tcsAvailable&&tcsInterruptAvailable,force);
 if(hasLiquidReading){waterLevelSensor.setValue(latestClassification.name);if(latestClassification.withinTolerance){waterFrequencySensor.setValue(latestRawFrequencyHz,force);if(latestClassification.hasWaterHeight)waterLevelMmSensor.setValue(latestClassification.waterHeightMm,force);}}
 if(tcsAvailable&&hasTcsReading&&millis()-lastTcsReadingMs<=ENTITY_EXPIRE_SECONDS*1000UL){
  lightRedPercentSensor.setValue(latestTcsReading.redPercent,force);lightGreenPercentSensor.setValue(latestTcsReading.greenPercent,force);
  lightBluePercentSensor.setValue(latestTcsReading.bluePercent,force);lightChromaticityXSensor.setValue(latestTcsReading.chromaticityX,force);
  lightChromaticityYSensor.setValue(latestTcsReading.chromaticityY,force);lightColorTemperatureSensor.setValue(latestTcsReading.colorTemperatureK,force);lightLuxSensor.setValue(latestTcsReading.lux,force);}
 if(rtcAvailable&&rtcTimeValid){DateTime now;if(readRtcDateTime(now,"PUBLISH_TIME_READ")){char text[6]={static_cast<char>('0'+now.hour()/10),static_cast<char>('0'+now.hour()%10),':',static_cast<char>('0'+now.minute()/10),static_cast<char>('0'+now.minute()%10),'\0'};rtcTimeSensor.setValue(text);}else setRtcAvailable(false,"RTC_TIME_READ_FAILED");}}
void publishDiagnostics(bool force){tcsStatusSensor.setValue(tcsStatus);tcsI2cErrorCountSensor.setValue(tcsI2cErrorCount,force);rtcAvailableSensor.setState(rtcAvailable,force);rtcI2cErrorCountSensor.setValue(rtcI2cErrorCount,force);mqttRecoveryCountSensor.setValue(mqttRecoveryCount,force);resetCauseSensor.setValue(bootResetCause);lastWatchdogPhaseSensor.setValue(lastWatchdogPhase);}
void updatePublications(){
 if(!mqtt.isConnected())return;unsigned long now=millis();
 if(pendingSketchIdentityPublish&&sketchIdentitySensor.setValue(SKETCH_IDENTITY))pendingSketchIdentityPublish=false;
 if(pendingUptimeRepublish||now-lastUptimePublishMs>=AUTOTERRA_UPTIME_PUBLISH_INTERVAL_MS){bool force=pendingUptimeRepublish;pendingUptimeRepublish=false;lastUptimePublishMs=now;publishUptime(force);}
 if(pendingSensorRepublish||now-lastSensorPublishMs>=SENSOR_PUBLISH_INTERVAL_MS){bool force=pendingSensorRepublish;pendingSensorRepublish=false;lastSensorPublishMs=now;publishSensorValues(force);publishDiagnostics(force||pendingDiagnosticRepublish);pendingDiagnosticRepublish=false;}
 else if(pendingDiagnosticRepublish){publishDiagnostics(true);pendingDiagnosticRepublish=false;}publishRtcStatus();}
void configureHomeAssistant(){
 device.enableExtendedUniqueIds();device.enableSharedAvailability();device.enableLastWill();
 device.setName(AUTOTERRA_HA_DEVICE_NAME);device.setManufacturer(AUTOTERRA_HA_MANUFACTURER);
 device.setModel(AUTOTERRA_HA_MODEL);device.setSoftwareVersion("ha-ntp-rtc-alarms-4r1");
 uptimeSensor.setName("AutoTerra Test Uptime");uptimeSensor.setObjectId("terrarium_ha_test_uptime_seconds");uptimeSensor.setIcon("mdi:timer-outline");uptimeSensor.setUnitOfMeasurement("s");uptimeSensor.setDeviceClass("duration");uptimeSensor.setStateClass("total_increasing");uptimeSensor.setCurrentValue(0);
 waterLevelSensor.setName("Water Level");waterLevelSensor.setObjectId("terrarium_water_level");waterLevelSensor.setIcon("mdi:waves-arrow-up");waterLevelSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 waterLevelMmSensor.setName("Water Level Height");waterLevelMmSensor.setObjectId("terrarium_water_level_mm");waterLevelMmSensor.setUnitOfMeasurement("mm");waterLevelMmSensor.setStateClass("measurement");waterLevelMmSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 waterFrequencySensor.setName("Water Level Frequency");waterFrequencySensor.setObjectId("terrarium_water_level_frequency");waterFrequencySensor.setUnitOfMeasurement("Hz");waterFrequencySensor.setStateClass("measurement");waterFrequencySensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 waterLevelValidSensor.setName("Water Level Valid");waterLevelValidSensor.setObjectId("terrarium_water_level_valid");waterLevelValidSensor.setIcon("mdi:waves-check");waterLevelValidSensor.setCurrentState(false);
 lightRedPercentSensor.setName("Light Red Share");lightRedPercentSensor.setObjectId("terrarium_light_red_percent");lightRedPercentSensor.setUnitOfMeasurement("%");lightRedPercentSensor.setStateClass("measurement");lightRedPercentSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 lightGreenPercentSensor.setName("Light Green Share");lightGreenPercentSensor.setObjectId("terrarium_light_green_percent");lightGreenPercentSensor.setUnitOfMeasurement("%");lightGreenPercentSensor.setStateClass("measurement");lightGreenPercentSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 lightBluePercentSensor.setName("Light Blue Share");lightBluePercentSensor.setObjectId("terrarium_light_blue_percent");lightBluePercentSensor.setUnitOfMeasurement("%");lightBluePercentSensor.setStateClass("measurement");lightBluePercentSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 lightChromaticityXSensor.setName("Light Chromaticity x");lightChromaticityXSensor.setObjectId("terrarium_light_chromaticity_x");lightChromaticityXSensor.setStateClass("measurement");lightChromaticityXSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 lightChromaticityYSensor.setName("Light Chromaticity y");lightChromaticityYSensor.setObjectId("terrarium_light_chromaticity_y");lightChromaticityYSensor.setStateClass("measurement");lightChromaticityYSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 rtcStatusSensor.setName("RTC Test Status");rtcStatusSensor.setObjectId("terrarium_rtc_test_status");rtcStatusSensor.setIcon("mdi:alarm");
 rtcTimeSensor.setName("RTC Time");rtcTimeSensor.setObjectId("terrarium_rtc_time");rtcTimeSensor.setIcon("mdi:clock-outline");rtcTimeSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 lightColorTemperatureSensor.setName("Light Color Temperature");lightColorTemperatureSensor.setObjectId("terrarium_light_color_temperature");lightColorTemperatureSensor.setUnitOfMeasurement("K");lightColorTemperatureSensor.setIcon("mdi:temperature-kelvin");lightColorTemperatureSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 lightLuxSensor.setName("Light Illuminance");lightLuxSensor.setObjectId("terrarium_light_lux");lightLuxSensor.setUnitOfMeasurement("lx");lightLuxSensor.setDeviceClass("illuminance");lightLuxSensor.setStateClass("measurement");lightLuxSensor.setExpireAfter(ENTITY_EXPIRE_SECONDS);
 lightSensorAvailableSensor.setName("Light Sensor Available");lightSensorAvailableSensor.setObjectId("terrarium_light_sensor_available");lightSensorAvailableSensor.setIcon("mdi:brightness-5");lightSensorAvailableSensor.setCurrentState(false);
 sketchIdentitySensor.setName("Sketch Identity");sketchIdentitySensor.setObjectId("terrarium_test4_sketch_identity");sketchIdentitySensor.setIcon("mdi:chip");
 tcsStatusSensor.setName("TCS34725 Status");tcsStatusSensor.setObjectId("terrarium_tcs_status");tcsStatusSensor.setIcon("mdi:brightness-5");
 tcsI2cErrorCountSensor.setName("TCS34725 I2C Error Count");tcsI2cErrorCountSensor.setObjectId("terrarium_tcs_i2c_error_count");tcsI2cErrorCountSensor.setIcon("mdi:counter");tcsI2cErrorCountSensor.setStateClass("total_increasing");
 rtcAvailableSensor.setName("RTC Available");rtcAvailableSensor.setObjectId("terrarium_rtc_available");rtcAvailableSensor.setIcon("mdi:clock-check-outline");rtcAvailableSensor.setCurrentState(false);
 rtcI2cErrorCountSensor.setName("RTC I2C Error Count");rtcI2cErrorCountSensor.setObjectId("terrarium_rtc_i2c_error_count");rtcI2cErrorCountSensor.setIcon("mdi:counter");rtcI2cErrorCountSensor.setStateClass("total_increasing");
 mqttRecoveryCountSensor.setName("MQTT Recovery Count");mqttRecoveryCountSensor.setObjectId("terrarium_mqtt_recovery_count");mqttRecoveryCountSensor.setIcon("mdi:counter");mqttRecoveryCountSensor.setStateClass("total_increasing");
 resetCauseSensor.setName("Reset Cause");resetCauseSensor.setObjectId("terrarium_test4_reset_cause");resetCauseSensor.setIcon("mdi:restart-alert");
 lastWatchdogPhaseSensor.setName("Last Watchdog Phase");lastWatchdogPhaseSensor.setObjectId("terrarium_test4_last_watchdog_phase");lastWatchdogPhaseSensor.setIcon("mdi:progress-alert");
 mqtt.onConnected(onMqttConnected);mqtt.onDisconnected(onMqttDisconnected);mqtt.onStateChanged(onMqttStateChanged);}
void printPeriodicSerialStatus(){
 unsigned long now=millis();if(now-lastSerialStatusMs<30000UL)return;lastSerialStatusMs=now;
 if(Serial){Serial.print(F("STATUS,uptime_s="));Serial.print(static_cast<uint32_t>(uptimeMilliseconds/1000ULL));
 Serial.print(F(",wifi="));Serial.print(WiFi.status());Serial.print(F(",mqtt="));Serial.print(mqtt.isConnected());
 Serial.print(F(",ota="));Serial.print(otaStarted);Serial.print(F(",tcs="));Serial.print(tcsAvailable);
 Serial.print(F(",tcs_errors="));Serial.print(tcsI2cErrorCount);Serial.print(F(",rtc="));Serial.print(rtcAvailable);
 Serial.print(F(",rtc_time_valid="));Serial.print(rtcTimeValid);Serial.print(F(",rtc_errors="));Serial.print(rtcI2cErrorCount);
 Serial.print(F(",rtc_status="));Serial.print(rtcStatus);Serial.print(F(",mqtt_recoveries="));Serial.println(mqttRecoveryCount);}}
void setup(){
 configureSafePinStates();bootResetCause=decodeResetCause();
 lastWatchdogPhase=decodeRetainedLoopPhase(strcmp(bootResetCause,"BOOT_WATCHDOG_RESET")==0);setLoopPhase(LOOP_PHASE_SETUP);
 Serial.begin(115200);unsigned long serialStart=millis();while(!Serial&&millis()-serialStart<AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS){}
 if(Serial){Serial.println();Serial.println(F("AutoTerra system test 4r1"));Serial.print(F("Sketch: "));Serial.println(SKETCH_IDENTITY);
 Serial.print(F("Reset cause: "));Serial.println(bootResetCause);Serial.print(F("Last watchdog phase: "));Serial.println(lastWatchdogPhase);
#ifdef AUTOTERRA_USING_EXAMPLE_CREDENTIALS
 Serial.println(F("WARNING: Credentials.example.h fallback is active."));
#endif
 }
 configureHomeAssistant();liquidInterruptAvailable=configureLiquidSensor();
 if(WiFi.status()==WL_NO_MODULE){wifiModuleAvailable=false;if(Serial)Serial.println(F("WiFi module not found; local RTC starts after 20 seconds."));}
 enableWatchdog();feedWatchdog();setLoopPhase(LOOP_PHASE_WIFI);beginWifiAttempt(millis());setLoopPhase(LOOP_PHASE_IDLE);}
void loop(){
 updateUptimeAccumulator();feedWatchdog();setLoopPhase(LOOP_PHASE_WIFI);updateWifi();
 setLoopPhase(LOOP_PHASE_OTA);updateOta();setLoopPhase(LOOP_PHASE_MQTT_START);ensureMqttStarted();
 setLoopPhase(LOOP_PHASE_MQTT_LOOP);updateMqtt();setLoopPhase(LOOP_PHASE_I2C_STARTUP);updateI2cInitialization();
 setLoopPhase(LOOP_PHASE_LIQUID);updateLiquidSensor();setLoopPhase(LOOP_PHASE_TCS_MEASUREMENT);updateTcsMeasurement();
 setLoopPhase(LOOP_PHASE_TCS_STALE_MONITOR);updateTcsStaleMonitor();setLoopPhase(LOOP_PHASE_TCS_RECOVERY);
 updateTcsRecovery();updateRtcRecovery();updateI2cRuntimeRecovery();setLoopPhase(LOOP_PHASE_RTC);updateRtcAlarms();
 setLoopPhase(LOOP_PHASE_NTP);updateNtpSync();setLoopPhase(LOOP_PHASE_HA_PUBLISH);updatePublications();
 setLoopPhase(LOOP_PHASE_SERIAL_STATUS);printPeriodicSerialStatus();setLoopPhase(LOOP_PHASE_IDLE);feedWatchdog();}
