// ====================================================================
// ESP32-S3 SUPER MINI FINAL FULL CODE
// - Power-On Startup Check Sequence:
//     Step 1: Pin 2, 3 & 7 (Buzzer/Power Link) ON -> OFF
//     Step 2: Pin 1 & 4 ON -> OFF
//     Step 3: Pin 1, 2, 3, 4 & 7 ALL ON -> OFF
// - 60Hz Output on Pin 1, 4 (Phase A), Pin 2 (Phase A), Pin 3 (Phase B)
// - Pin 10, 11, 12 Common Signal Trigger (1s restore hold)
// - Pin 3 1.5s Off-Hold + Web Toggle ("Back Upper Light")
//   -> Uses realIndInput (switch1Active || switch4Active || signalActive)
// - Pin 14 Triggers Pin 8 + Pin 2/3 ONLY if Web Low Beam is ON
// - Pin 7 = Buzzer / Power Link Output (Syncs with Signal Loss Alert Blink)
// - Pin 9 = Single Master PWM Brightness Control (No separate pattern brightness)
// - Web Toggle: "Signal Loss Indicate ON / OFF" + Full 3D CSS + Cache Fix
// ====================================================================

#include <WiFi.h>
#include <WebServer.h>
#include <EEPROM.h>

// রিলে/ড্রাইভার টাইপ: Active High এর জন্য 0, Active Low এর জন্য 1
#define RELAY_ACTIVE_LOW 0

const char* ssid     = "HONER 200";
const char* password = "123456789";

WebServer server(80);

// ====================================================================
// 1. INPUT PINS
// ====================================================================
#define SIGNAL_PIN      10   // Main Signal Input Pin (GPIO 10)
#define SWITCH_PIN_1    11   // Hardware Switch for Pin 1 (GPIO 11)
#define SWITCH_PIN_4    12   // Hardware Switch for Pin 4 (GPIO 12)
#define SWITCH_PIN_2_3  13   // Common Hardware Switch for Pin 2 & Pin 3 - Back Light (GPIO 13)
#define SWITCH_PIN_8    14   // Hardware Switch for Pin 8 (Low Beam) + Pin 2/3 link (GPIO 14)

// ====================================================================
// 2. OUTPUT PINS
// ====================================================================
#define RELAY1          1    // 60Hz Phase-A Output 1 - Indicator (GPIO 1)
#define RELAY2          2    // 60Hz Phase-A Output - Back Light Ch 1 (GPIO 2)
#define RELAY3          3    // 60Hz Phase-B (Inverted) Output - Back Light Ch 2 (GPIO 3)
#define RELAY4_PIN      4    // 60Hz Phase-A Output 4 - Indicator (GPIO 4)
#define BUZZER_PIN      7    // Buzzer / Power Link Output for Signal Loss Alert & Startup (GPIO 7)
#define RELAY_LOW_BEAM  8    // Low Beam Relay Output (GPIO 8)
#define LEDPIN          9    // Single Master PWM Brightness Output Pin (GPIO 9)

// ====================================================================
// PWM & 60Hz COMPLEMENTARY CLOCK CONFIGURATION
// ====================================================================
#define PWM_FREQ        5000
#define PWM_RESOLUTION  8

const unsigned long HALF_PERIOD_60HZ_US = 8333; 
unsigned long last60HzToggleMicros = 0;
bool phaseA_High = true; 

bool pin1LogicalOn = false;
bool pin2LogicalOn = false;
bool pin3LogicalOn = false;
bool pin4LogicalOn = false;

const unsigned long PIN3_OFF_HOLD_MS = 1500; 
unsigned long lastPin14ActiveMillis = 0;
bool pin3InHoldOff = false;

// ================= SIGNAL LOSS ALERT VARIABLES =================
bool signalLossEnable = true;             // Web switch: "Signal Loss Indicate ON / OFF"
uint8_t signalLossDelayMin = 1;           // ডিফল্ট ১ মিনিট (ওয়েব পেজ থেকে পরিবর্তনযোগ্য)
unsigned long lastAnyInputMillis = 0;     // ১১, ১২, ১৩, ১৪ পিনে শেষ কখন সিগন্যাল এসেছিল
bool signalLossAlertActive = false;       // অ্যালার্ট মোড চালু আছে কি না

// 3 বার দ্রুত জ্বলা-নেভা (মোট ~0.6–1 সেকেন্ড) + 2 সেকেন্ড অফ সিকোয়েন্স
const unsigned long alertStepDurations[] = {120, 120, 120, 120, 120, 2000};
const bool alertStepStates[]               = {true, false, true, false, true, false};
const int ALERT_STEPS_COUNT = 6;
int alertStepIndex = 0;
unsigned long lastAlertStepMillis = 0;
bool alertBlinkOn = false;

// ================= STATES & MEMORY =================
bool bikeIndicatorState = false; 
bool relay2State = false;        
bool relay4State = false;        
bool relay5State = false;        
bool lowBeamState = false;       
bool pin3CutEnable = true;       

uint8_t selBackPattern = 1;
uint8_t selFrontRearPattern = 1;

bool signalActive = false;
bool waitingRestore = false;
bool lastSignal = false;
unsigned long signalTimer = 0;

uint8_t brightness = 100; 
int lastAppliedPWM = -1;

// ================= PATTERNS =================
int p_back_high_1[] = {1,0,1,0,1,0,0,0,0,0};
int p_back_low_1[]  = {0,0,0,0,0,1,0,1,0,1};
int p_back_high_2[] = {1,1,1,0,0,0,1,1,1,0};
int p_back_low_2[]  = {0,0,0,1,1,1,0,0,0,1};
int p_back_high_3[] = {1,0,0,1,0,0,1,0,0,1};
int p_back_low_3[]  = {0,1,1,0,1,1,0,1,1,0};
int p_back_high_4[] = {1,1,0,0,1,1,0,0,1,1};
int p_back_low_4[]  = {1,1,0,0,1,1,0,0,1,1};
int p_back_high_5[] = {1,0,1,1,0,1,0,0,1,1};
int p_back_low_5[]  = {0,1,0,0,1,0,1,1,0,0};

int p_ind_1[] = {1,0,1,0,1,0,0,0,0,0};
int p_ind_2[] = {1,1,1,0,0,0,1,1,1,0};
int p_ind_3[] = {1,0,0,1,0,0,1,0,0,1};
int p_ind_4[] = {1,1,0,0,1,1,0,0,1,1};
int p_ind_5[] = {1,0,1,1,0,1,0,0,1,1};

int* patternBackHigh = p_back_high_1;
int* patternBackLow  = p_back_low_1;
int* patternInd      = p_ind_1;

int backPatternIndex = 0;
int indPatternIndex  = 0;

unsigned long lastBackPatternTime = 0;
unsigned long backPatternDelay = 80;
unsigned long lastFRPatternTime = 0;
unsigned long frPatternDelay = 80;

// ================= RELAY & PWM WRITE =================
void setRelayPin(int pin, bool state){
#if RELAY_ACTIVE_LOW 
    digitalWrite(pin, state ? LOW : HIGH); 
#else
    digitalWrite(pin, state ? HIGH : LOW); 
#endif
}

void writeSafePWM(int pwmVal) {
    if (pwmVal != lastAppliedPWM) {
        ledcWrite(LEDPIN, pwmVal);
        lastAppliedPWM = pwmVal;
    }
}

void update60HzComplementaryOutputs() {
    unsigned long nowUs = micros();
    if (nowUs - last60HzToggleMicros >= HALF_PERIOD_60HZ_US) {
        last60HzToggleMicros = nowUs;
        phaseA_High = !phaseA_High; 
    }

    setRelayPin(RELAY1,     (pin1LogicalOn && phaseA_High));
    setRelayPin(RELAY4_PIN, (pin4LogicalOn && phaseA_High));
    setRelayPin(RELAY2,     (pin2LogicalOn && phaseA_High));
    setRelayPin(RELAY3,     (pin3LogicalOn && !phaseA_High));
}

void updatePatternPointers() {
    if (selBackPattern == 2)      { patternBackHigh = p_back_high_2; patternBackLow = p_back_low_2; }
    else if (selBackPattern == 3) { patternBackHigh = p_back_high_3; patternBackLow = p_back_low_3; }
    else if (selBackPattern == 4) { patternBackHigh = p_back_high_4; patternBackLow = p_back_low_4; }
    else if (selBackPattern == 5) { patternBackHigh = p_back_high_5; patternBackLow = p_back_low_5; }
    else                          { patternBackHigh = p_back_high_1; patternBackLow = p_back_low_1; }

    if (selFrontRearPattern == 2)      patternInd = p_ind_2;
    else if (selFrontRearPattern == 3) patternInd = p_ind_3;
    else if (selFrontRearPattern == 4) patternInd = p_ind_4;
    else if (selFrontRearPattern == 5) patternInd = p_ind_5;
    else                               patternInd = p_ind_1;
}

// শুধুমাত্র ফ্রন্ট পেজের মেইন ব্রাইটনেস স্লাইডার সবক্ষেত্রে সমানভাবে কাজ করবে
void handleDynamicPWM() {
    writeSafePWM(map(brightness, 0, 100, 0, 255));
}

// ================= SIGNAL LOSS CHECKER (PINS 11, 12, 13, 14) =================
void checkSignalLossAlert() {
    unsigned long nowMs = millis();

    if (!signalLossEnable) {
        signalLossAlertActive = false;
        alertBlinkOn = false;
        alertStepIndex = 0;
        lastAnyInputMillis = nowMs;
        return;
    }

    bool anyInputHigh = (digitalRead(SWITCH_PIN_1)   == HIGH ||
                         digitalRead(SWITCH_PIN_4)   == HIGH ||
                         digitalRead(SWITCH_PIN_2_3) == HIGH ||
                         digitalRead(SWITCH_PIN_8)   == HIGH);

    if (anyInputHigh) {
        lastAnyInputMillis = nowMs;
        signalLossAlertActive = false;
        alertBlinkOn = false;
        alertStepIndex = 0;
        return;
    }

    unsigned long timeoutMs = (unsigned long)signalLossDelayMin * 60000UL;
    if (signalLossDelayMin > 0 && (nowMs - lastAnyInputMillis >= timeoutMs)) {
        if (!signalLossAlertActive) {
            signalLossAlertActive = true;
            alertStepIndex = 0;
            lastAlertStepMillis = nowMs;
            alertBlinkOn = alertStepStates[0];
        } else {
            if (nowMs - lastAlertStepMillis >= alertStepDurations[alertStepIndex]) {
                lastAlertStepMillis = nowMs;
                alertStepIndex++;
                if (alertStepIndex >= ALERT_STEPS_COUNT) alertStepIndex = 0;
                alertBlinkOn = alertStepStates[alertStepIndex];
            }
        }
    }
}

// ================= APPLY =================
void applyRelays(){
    if (signalLossAlertActive) {
        pin1LogicalOn = alertBlinkOn;
        pin2LogicalOn = alertBlinkOn;
        pin3LogicalOn = alertBlinkOn;
        pin4LogicalOn = alertBlinkOn;
        update60HzComplementaryOutputs();
        setRelayPin(BUZZER_PIN, alertBlinkOn);
        setRelayPin(RELAY_LOW_BEAM, false);
        handleDynamicPWM();
        return;
    }

    setRelayPin(BUZZER_PIN, false);

    bool switch1Active  = (digitalRead(SWITCH_PIN_1) == HIGH);
    bool switch4Active  = (digitalRead(SWITCH_PIN_4) == HIGH);
    bool switch13Active = (digitalRead(SWITCH_PIN_2_3) == HIGH);
    bool switch14Active = (digitalRead(SWITCH_PIN_8) == HIGH);

    bool lowBeamOutputOn = (switch14Active && lowBeamState);
    bool backLightSwitchActive = (switch13Active || lowBeamOutputOn);

    // ---------------- Indicator (Pin 1 & Pin 4) ----------------
    bool indTarget = false;
    if(signalActive) {
        indTarget = true;
    } else if(relay5State && bikeIndicatorState) {
        indTarget = patternInd[indPatternIndex]; 
    } else {
        indTarget = bikeIndicatorState;
    }

    if (signalActive) {
        pin1LogicalOn = switch1Active;
        pin4LogicalOn = switch4Active;
    } 
    else if (relay5State) {
        pin1LogicalOn = indTarget;
        pin4LogicalOn = indTarget;
    } 
    else {
        pin1LogicalOn = switch1Active ? indTarget : false;
        pin4LogicalOn = switch4Active ? indTarget : false;
    }

    // ---------------- Pin 3 Off-Hold Timer (1.5s) ----------------
    // Indicator Burst (relay5State) অন থাকুক বা অফ থাকুক—
    // শুধুমাত্র আসল ইন্ডিকেটর সিগন্যাল (পিন ১০, ১১ বা ১২) এলেই পিন ৩ ১.৫ সেকেন্ডের জন্য অফ/হোল্ড হবে।
    unsigned long nowMs = millis();
    bool realIndInput = (switch1Active || switch4Active || signalActive);

    if (realIndInput) {
        lastPin14ActiveMillis = nowMs;
        pin3InHoldOff = true;
    } else if (pin3InHoldOff && (nowMs - lastPin14ActiveMillis >= PIN3_OFF_HOLD_MS)) {
        pin3InHoldOff = false;
    }

    // ---------------- Back Light / Back Burst (Pin 2 & Pin 3) ----------------
    bool r2LogicalTarget = false;
    bool r3LogicalTarget = false;
    if(relay4State && relay2State){
        r2LogicalTarget = patternBackHigh[backPatternIndex]; 
        r3LogicalTarget = patternBackLow[backPatternIndex]; 
    } else {
        r2LogicalTarget = relay2State;          
        r3LogicalTarget = relay2State;          
    }
    pin2LogicalOn = backLightSwitchActive ? r2LogicalTarget : false;

    if (pin3CutEnable && pin3InHoldOff) {
        pin3LogicalOn = false;
    } else {
        pin3LogicalOn = backLightSwitchActive ? r3LogicalTarget : false;
    }

    update60HzComplementaryOutputs();
    setRelayPin(RELAY_LOW_BEAM, lowBeamOutputOn);
    handleDynamicPWM();
}

// ================= EEPROM =================
void saveState(){
    EEPROM.write(0, bikeIndicatorState);
    EEPROM.write(1, relay2State);
    EEPROM.write(3, relay4State);
    EEPROM.write(4, relay5State);
    EEPROM.write(5, brightness);
    
    EEPROM.write(18, signalLossEnable);
    EEPROM.write(20, selBackPattern);       
    EEPROM.write(21, selFrontRearPattern); 
    
    EEPROM.put(22, backPatternDelay); 
    EEPROM.put(26, frPatternDelay);   
    EEPROM.write(30, lowBeamState);  

    EEPROM.write(34, pin3CutEnable);
    EEPROM.write(36, signalLossDelayMin);

    EEPROM.commit();
}

void loadState(){
    bikeIndicatorState = EEPROM.read(0);
    relay2State = EEPROM.read(1);
    relay4State = EEPROM.read(3);
    relay5State = EEPROM.read(4);
    brightness = EEPROM.read(5);
    
    signalLossEnable = EEPROM.read(18);
    selBackPattern = EEPROM.read(20);
    selFrontRearPattern = EEPROM.read(21);
    
    EEPROM.get(22, backPatternDelay);
    EEPROM.get(26, frPatternDelay);
    lowBeamState = EEPROM.read(30);    

    pin3CutEnable = EEPROM.read(34);
    signalLossDelayMin = EEPROM.read(36);

    if(bikeIndicatorState > 1) bikeIndicatorState = false;
    if(brightness > 100) brightness = 100;
    if(signalLossEnable > 1) signalLossEnable = true;
    if(lowBeamState > 1) lowBeamState = false;
    if(pin3CutEnable > 1) pin3CutEnable = true;
    if(signalLossDelayMin < 1 || signalLossDelayMin > 60) signalLossDelayMin = 1;
    
    if(selBackPattern < 1 || selBackPattern > 5) selBackPattern = 1;
    if(selFrontRearPattern < 1 || selFrontRearPattern > 5) selFrontRearPattern = 1;
    if(backPatternDelay == 0 || backPatternDelay > 5000) backPatternDelay = 80;
    if(frPatternDelay == 0 || frPatternDelay > 5000) frPatternDelay = 80;

    updatePatternPointers();
}

// ================= TOGGLE & CONFIG FUNCTIONS =================
void toggleBikeIndicator(){ bikeIndicatorState = !bikeIndicatorState; applyRelays(); saveState(); server.send(200,"text/plain","OK"); }
void toggleRelay2(){ relay2State = !relay2State; applyRelays(); saveState(); server.send(200,"text/plain","OK"); }
void toggleRelay4(){ relay4State = !relay4State; applyRelays(); saveState(); server.send(200,"text/plain","OK"); }
void toggleRelay5(){ relay5State = !relay5State; applyRelays(); saveState(); server.send(200,"text/plain","OK"); }
void toggleLowBeam(){ lowBeamState = !lowBeamState; applyRelays(); saveState(); server.send(200, "text/plain", "OK"); }
void togglePin3Cut(){ pin3CutEnable = !pin3CutEnable; applyRelays(); saveState(); server.send(200, "text/plain", "OK"); }

void toggleSignalLoss(){
    signalLossEnable = !signalLossEnable;
    lastAnyInputMillis = millis();
    if (!signalLossEnable) signalLossAlertActive = false;
    applyRelays();
    saveState();
    server.send(200, "text/plain", "OK");
}

void setBackPatternRoute(){
    if(server.hasArg("v")){ selBackPattern = constrain(server.arg("v").toInt(), 1, 5); updatePatternPointers(); applyRelays(); saveState(); }
    server.send(200, "text/plain", "OK");
}

void setFrontRearPatternRoute(){
    if(server.hasArg("v")){ selFrontRearPattern = constrain(server.arg("v").toInt(), 1, 5); updatePatternPointers(); applyRelays(); saveState(); }
    server.send(200, "text/plain", "OK");
}

void setPatternSpeedConfig(){
    if(server.hasArg("bs"))  backPatternDelay = constrain(server.arg("bs").toInt(), 10, 5000);
    if(server.hasArg("frs")) frPatternDelay = constrain(server.arg("frs").toInt(), 10, 5000);
    if(server.hasArg("slt")) {
        signalLossDelayMin = constrain(server.arg("slt").toInt(), 1, 60);
        lastAnyInputMillis = millis();
        signalLossAlertActive = false;
    }
    applyRelays();
    saveState();
    server.send(200, "text/plain", "OK");
}

void setBrightness(){
    if(server.hasArg("v")){ brightness = constrain(server.arg("v").toInt(), 0, 100); applyRelays(); saveState(); }
    server.send(200,"text/plain","OK");
}

// ================= SIGNAL (PIN 10, 11, 12) =================
void checkSignal(){
    bool sig = (digitalRead(SIGNAL_PIN) == HIGH || 
                digitalRead(SWITCH_PIN_1) == HIGH || 
                digitalRead(SWITCH_PIN_4) == HIGH);

    if(sig == HIGH){
        signalActive = true;
        waitingRestore = false;
    }
    else {
        if(lastSignal == HIGH){
            signalTimer = millis();
            waitingRestore = true;
        }
        if(waitingRestore){
            if(millis() - signalTimer >= 1000){
                signalActive = false;
                waitingRestore = false;
            }
        }
    }
    if (sig != lastSignal || waitingRestore) {
        applyRelays();
    }
    lastSignal = sig;
}

void runPattern(){
    unsigned long currentMillis = millis();
    bool mustApply = false;
    
    if(currentMillis - lastBackPatternTime >= backPatternDelay){
        lastBackPatternTime = currentMillis;
        backPatternIndex++;
        if(backPatternIndex >= 10) backPatternIndex = 0;
        if(relay4State && relay2State) mustApply = true;
    }

    if(currentMillis - lastFRPatternTime >= frPatternDelay){
        lastFRPatternTime = currentMillis;
        indPatternIndex++;
        if(indPatternIndex >= 10) indPatternIndex = 0;
        if(relay5State && bikeIndicatorState) mustApply = true;
    }

    if(mustApply) applyRelays();
}

void sendStatus(){
    String json="{";
    json+="\"ind\":"+String(bikeIndicatorState);
    json+=",\"r2\":"+String(relay2State);
    json+=",\"r4\":"+String(relay4State);
    json+=",\"r5\":"+String(relay5State);
    json+=",\"sig\":"+String(signalActive);
    json+=",\"br\":"+String(brightness);
    json+=",\"ao\":"+String(signalLossEnable); 
    json+=",\"lb\":"+String(lowBeamState);   
    json+=",\"p3c\":"+String(pin3CutEnable);
    json+=",\"bp\":"+String(selBackPattern);       
    json+=",\"fr\":"+String(selFrontRearPattern); 
    json+=",\"bs\":"+String(backPatternDelay);  
    json+=",\"frs\":"+String(frPatternDelay);   
    json+=",\"slt\":"+String(signalLossDelayMin);
    json+="}";
    server.send(200,"application/json",json);
}

// ================= WEB PAGE (FULL 3D DESIGN + CACHE FIX) =================
void handleRoot(){
    String html=R"====(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name='viewport' content='width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no'>
<title>Helmet LED Control</title>
<style>
* { box-sizing: border-box; margin: 0; padding: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }

body {
    background: radial-gradient(circle at top, #141b2d 0%, #090d16 100%);
    color: #f8fafc;
    text-align: center;
    padding: 25px 16px;
    overflow-x: hidden;
    min-height: 100vh;
}

.header-bar {
    display: flex;
    justify-content: space-between;
    align-items: center;
    max-width: 440px;
    margin: 0 auto 25px auto;
    padding: 0 5px;
}

h2 {
    font-size: 20px;
    font-weight: 700;
    color: #38bdf8;
    text-transform: uppercase;
    letter-spacing: 1.5px;
    text-shadow: 0 0 20px rgba(56, 189, 248, 0.4);
}

.burger-menu {
    font-size: 28px;
    color: #38bdf8;
    cursor: pointer;
    user-select: none;
    transition: transform 0.2s;
    line-height: 1;
}
.burger-menu:active { transform: scale(0.85); }

.side-panel {
    position: fixed;
    top: 0;
    right: -290px; 
    width: 280px;
    height: 100%;
    background: rgba(11, 15, 25, 0.97);
    backdrop-filter: blur(25px);
    -webkit-backdrop-filter: blur(25px);
    box-shadow: -10px 0 35px rgba(0,0,0,0.7);
    z-index: 100;
    transition: right 0.4s cubic-bezier(0.16, 1, 0.3, 1);
    padding: 25px 20px;
    text-align: left;
    border-left: 1px solid rgba(255, 255, 255, 0.08);
    display: flex;
    flex-direction: column;
    overflow-y: auto;
}
.side-panel.open { right: 0; }
.side-panel h4 { font-size: 14px; color: #94a3b8; margin-bottom: 20px; border-bottom: 1px solid rgba(255,255,255,0.1); padding-bottom: 12px; text-transform: uppercase; letter-spacing: 1px; }
.close-btn { font-size: 28px; color: #94a3b8; float: right; cursor: pointer; margin-top: -8px; line-height: 1; }

.dropdown-box {
    margin-bottom: 22px;
    display: flex;
    flex-direction: column;
    gap: 8px;
    background: rgba(255, 255, 255, 0.03);
    padding: 12px;
    border-radius: 16px;
    border: 1px solid rgba(255, 255, 255, 0.05);
}
.dropdown-box label {
    font-size: 10px;
    font-weight: 700;
    color: #38bdf8;
    text-transform: uppercase;
    letter-spacing: 1px;
}
.pattern-select {
    width: 100%;
    padding: 12px;
    background: linear-gradient(135deg, #1e293b 0%, #0f172a 100%);
    border: 1px solid rgba(56, 189, 248, 0.25);
    color: #fff;
    font-size: 12px;
    font-weight: 600;
    border-radius: 12px;
    outline: none;
    cursor: pointer;
    box-shadow: inset 0 1px 2px rgba(255,255,255,0.1), 0 4px 10px rgba(0,0,0,0.4);
}
.speed-input-container {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 10px;
    margin-top: 6px;
}
.speed-input-container span { font-size: 10px; color: #94a3b8; font-weight: 600; text-transform: uppercase;}
.speed-input-container input {
    width: 75px;
    background: #0b0f19;
    border: 1px solid rgba(255,255,255,0.15);
    color: #fff;
    padding: 8px;
    border-radius: 8px;
    font-size: 12px;
    text-align: center;
    outline: none;
}
.speed-input-container input:focus { border-color: #38bdf8; }

.speed-submit-btn {
    width: 100%;
    background: linear-gradient(135deg, #38bdf8 0%, #0284c7 100%);
    border: none;
    color: #090d16;
    padding: 10px 0;
    border-radius: 10px;
    font-size: 11px;
    font-weight: 700;
    letter-spacing: 0.5px;
    cursor: pointer;
    margin-top: 4px;
    box-shadow: 0 4px 12px rgba(56, 189, 248, 0.2);
}

.menu-btn {
    width: 100%;
    padding: 14px 10px;
    border-radius: 14px;
    font-size: 11px; 
    font-weight: 700;
    text-transform: uppercase;
    letter-spacing: 0.5px;
    cursor: pointer;
    transition: all 0.15s ease-in-out;
    outline: none;
    border: 1px solid #7f1d1d;
    background: linear-gradient(135deg, #ef4444 0%, #991b1b 100%);
    color: #ffffff;
    box-shadow: 0 5px 0 #7f1d1d, 0 6px 12px rgba(0,0,0,0.4), inset 0 2px 3px rgba(255,255,255,0.3);
    text-shadow: 0 1px 2px rgba(0,0,0,0.6);
    line-height: 1.3;
    margin-bottom: 16px;
}
.menu-btn:active { transform: translateY(3px); box-shadow: 0 2px 0 #7f1d1d, 0 3px 6px rgba(0,0,0,0.4), inset 0 2px 4px rgba(0,0,0,0.4); }
.menu-btn.active {
    border: 1px solid #064e3b;
    background: linear-gradient(135deg, #10b981 0%, #065f46 100%);
    color: #ffffff;
    box-shadow: 0 5px 0 #064e3b, 0 6px 15px rgba(16, 185, 129, 0.3), inset 0 2px 3px rgba(255,255,255,0.4);
}
.menu-btn.active:active { transform: translateY(3px); box-shadow: 0 2px 0 #064e3b, 0 3px 6px rgba(0,0,0,0.4), inset 0 2px 4px rgba(0,0,0,0.5); }

.note-container {
    margin-top: 10px; 
    background: rgba(15, 23, 42, 0.8);
    border: 1px solid rgba(255, 255, 255, 0.1);
    border-radius: 14px;
    padding: 10px;
    height: 130px;
    display: flex;
    flex-direction: column;
    box-shadow: inset 0 2px 8px rgba(0,0,0,0.5);
}
.note-title { font-size: 11px; font-weight: 700; color: #38bdf8; text-transform: uppercase; margin-bottom: 6px; }
.note-iframe { width: 100%; height: 100%; border: none; background: #090d16; color: #38bdf8; border-radius: 8px; padding: 5px; }

.container { max-width: 440px; margin: 0 auto; }
.wrap { display: grid; grid-template-columns: 1fr 1fr; gap: 16px; margin-bottom: 20px; }

.card {
    backdrop-filter: blur(12px);
    -webkit-backdrop-filter: blur(12px);
    border: 1px solid rgba(255, 255, 255, 0.06);
    padding: 20px 14px;
    border-radius: 24px;
    display: flex;
    flex-direction: column;
    align-items: center;
    justify-content: space-between;
    box-shadow: 0 8px 32px rgba(0, 0, 0, 0.3);
    transition: transform 0.2s;
}
.card h3 { font-size: 11px; font-weight: 600; color: #cbd5e1; margin-bottom: 16px; letter-spacing: 0.8px; text-transform: uppercase; text-shadow: 0 1px 4px rgba(0,0,0,0.5); }

.panel-blue { background: linear-gradient(135deg, rgba(56, 189, 248, 0.1), rgba(15, 23, 42, 0.6)); }
.panel-red { background: linear-gradient(135deg, rgba(239, 68, 68, 0.1), rgba(15, 23, 42, 0.6)); }
.panel-orange { background: linear-gradient(135deg, rgba(249, 115, 22, 0.1), rgba(15, 23, 42, 0.6)); }

.card.full-span { grid-column: 1 / span 2; }

.logo { 
    width: 88px; 
    height: 88px; 
    cursor: pointer; 
    border-radius: 50%; 
    overflow: hidden; 
    transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1); 
    background: #0f172a;
    padding: 3px;
    border: 3px solid #334155;
}
.logo img { width: 100%; height: 100%; object-fit: cover; border-radius: 50%; }

#b_ind.off { border-color: rgba(56, 189, 248, 0.3); }
#b_ind.on { border-color: #38bdf8; box-shadow: 0 0 25px rgba(56, 189, 248, 0.8); transform: scale(1.04); }
#b2.off { border-color: rgba(239, 68, 68, 0.3); }
#b2.on { border-color: #ef4444; box-shadow: 0 0 25px rgba(239, 68, 68, 0.8); transform: scale(1.04); }
#b7.off { border-color: rgba(249, 115, 22, 0.3); }
#b7.on { border-color: #f97316; box-shadow: 0 0 25px rgba(249, 115, 22, 0.8); transform: scale(1.04); }

.card.middle-yellow { 
    grid-column: 1 / span 2; 
    flex-direction: column; 
    align-items: center;
    padding: 18px 24px; 
    background: linear-gradient(135deg, rgba(234, 179, 8, 0.08), rgba(15, 23, 42, 0.6)); 
}
.combo-header { width: 100%; text-align: center; margin-bottom: 12px; }
.combo-body { display: flex; justify-content: space-around; width: 100%; align-items: center; gap: 15px; }
.combo-item { display: flex; flex-direction: column; align-items: center; gap: 5px; }
.combo-item span { font-size: 10px; color: #cbd5e1; text-transform: uppercase; }

#b5 { width: 72px; height: 72px; }
#b5.off { border-color: rgba(234, 179, 8, 0.3); }
#b5.on { border-color: #eab308; box-shadow: 0 0 25px rgba(234, 179, 8, 0.8); transform: scale(1.04); }

#b4 { width: 72px; height: 72px; }
#b4.off { border-color: rgba(249, 115, 22, 0.3); }
#b4.on { border-color: #f97316; box-shadow: 0 0 25px rgba(249, 115, 22, 0.8); transform: scale(1.04); }

.control-panel { background: rgba(15, 23, 42, 0.6); backdrop-filter: blur(12px); border: 1px solid rgba(255, 255, 255, 0.06); border-radius: 28px; padding: 20px; margin-top: 15px; } 
.panel-header { display: flex; justify-content: space-between; align-items: center; margin-bottom: 20px; padding: 0 4px; } 
.panel-header h3 { font-size: 13px; color: #94a3b8; letter-spacing: 0.5px; } 
.status-container { display: flex; align-items: center; gap: 8px; font-size: 13px; color: #94a3b8; font-weight: 600;} 
.led { width: 10px; height: 10px; border-radius: 50%; display: inline-block; background: #ef4444; box-shadow: 0 0 10px rgba(239, 68, 68, 0.7); } 
.ledon { background: #10b981; box-shadow: 0 0 15px #10b981; } 
.slider-container { position: relative; width: 100%; height: 54px; background: #0b0f19; border-radius: 16px; overflow: hidden; display: flex; align-items: center; border: 1px solid rgba(255,255,255,0.05); } 
input[type='range'] { -webkit-appearance: none; width: 100%; height: 100%; background: transparent; outline: none; position: absolute; top: 0; left: 0; z-index: 2; cursor: pointer; } 
.slider-bar { position: absolute; top: 0; left: 0; height: 100%; background: #10b981; width: 100%; z-index: 1; pointer-events: none; transition: width 0.05s linear, background-color 0.3s ease; } 
.slider-text { position: absolute; width: 100%; display: flex; justify-content: space-between; padding: 0 18px; z-index: 3; pointer-events: none; font-size: 13px; font-weight: 800; color: #ffffff; letter-spacing: 0.5px; mix-blend-mode: difference; } 
input[type='range']::-webkit-slider-thumb { -webkit-appearance: none; width: 30px; height: 55px; } 
input[type='range']::-moz-range-thumb { width: 30px; height: 55px; background: transparent; border: none; }
</style>
</head>
<body>

<div class="header-bar">
    <h2>Helmet LED Control</h2>
    <div class="burger-menu" onclick="toggleMenu()">&#9776;</div>
</div>

<div id="sidePanel" class="side-panel">
    <span class="close-btn" onclick="toggleMenu()">&times;</span>
    <h4>Menu</h4>
    
   <div class="dropdown-box">
        <label for="frPatternSelect">Indicator Pattern</label>
        <select id="frPatternSelect" class="pattern-select" onchange="changeFRStyle(this.value)">
            <option value="1">Pattern Style 1</option>
            <option value="2">Pattern Style 2</option>
            <option value="3">Pattern Style 3</option>
            <option value="4">Pattern Style 4</option>
            <option value="5">Pattern Style 5</option>
        </select>
        <div class="speed-input-container">
            <span>Speed (ms)</span>
            <input type="number" id="frSpeedInput" min="10" max="5000" placeholder="ms">
        </div>
    </div>

    <div class="dropdown-box">
        <label for="backPatternSelect">Back Light Pattern</label>
        <select id="backPatternSelect" class="pattern-select" onchange="changeBackStyle(this.value)">
            <option value="1">Pattern Style 1</option>
            <option value="2">Pattern Style 2</option>
            <option value="3">Pattern Style 3</option>
            <option value="4">Pattern Style 4</option>
            <option value="5">Pattern Style 5</option>
        </select>
        <div class="speed-input-container">
            <span>Speed (ms)</span>
            <input type="number" id="backSpeedInput" min="10" max="5000" placeholder="ms">
        </div>
        <div class="speed-input-container">
            <span>Signal Loss (min)</span>
            <input type="number" id="signalLossInput" min="1" max="60" placeholder="min">
        </div>
        <button class="speed-submit-btn" onclick="saveSpeeds()">SET PATTERN CONFIG</button>
    </div>
    
    <button id="aoBtn" class="menu-btn" onclick="tgSignalLoss()">Signal Loss Indicate ON</button>
    <button id="p3cBtn" class="menu-btn" onclick="tgPin3Cut()">Back Upper Light ON</button>
    
    <div class="note-container">
        <div class="note-title">NOTES........</div>
        <iframe class="note-iframe" src="https://raw.githack.com/pappuroy0482/Helmet-LED-Control/refs/heads/main/Update%20Not/Upload%20.txt"></iframe>
    </div>
</div>

<div class="container">
    <div class='wrap'>
        <div class='card panel-blue full-span'>
            <h3>Indicator</h3>
            <div id='b_ind' class='logo off' onclick='tgInd()'>
                <img src='https://raw.githubusercontent.com/pappuroy0482/Helmet-LED-Control/refs/heads/main/Helmet%20LED%20button%20photo/Front%20Led.png' alt='Indicator'>
            </div>
        </div>
        
        <div class='card panel-red'><h3>Back Light</h3><div id='b2' class='logo off' onclick='tg(2)'><img src='https://raw.githubusercontent.com/pappuroy0482/Helmet-LED-Control/refs/heads/main/Helmet%20LED%20button%20photo/Back%20Led.jpg' alt='Back Light'></div></div>
        <div class='card panel-orange'><h3>Low Beam</h3><div id='b7' class='logo off' onclick='tg(7)'><img src='https://raw.githubusercontent.com/pappuroy0482/Helmet-LED-Control/refs/heads/main/Helmet%20LED%20button%20photo/Back%20Burst.jpg' alt='Low Beam'></div></div>
        
        <div class='card middle-yellow'>
            <div class="combo-header"><h3>BURST MODES</h3></div>
            <div class="combo-body">
                <div class="combo-item">
                    <span>Indicator Burst</span>
                    <div id='b5' class='logo off' onclick='tg(5)'><img src='https://raw.githubusercontent.com/pappuroy0482/Helmet-LED-Control/refs/heads/main/Helmet%20LED%20button%20photo/INDICATOR%20BURST.jpg' alt='Indicator'></div>
                </div>
                <div class="combo-item">
                    <span>Back Burst</span>
                    <div id='b4' class='logo off' onclick='tg(4)'><img src='https://raw.githubusercontent.com/pappuroy0482/Helmet-LED-Control/refs/heads/main/Helmet%20LED%20button%20photo/Back%20Burst.jpg' alt='Burst'></div>
                </div>
            </div>
        </div>
    </div>
    
    <div class='control-panel'>
        <div class="panel-header">
            <h3>SYSTEM STATUS</h3>
            <div class="status-container">Signal: <span id='sig' class='led'></span></div>
        </div>
        <div class='slider-container'>
            <input type='range' min='0' max='100' value='100' id='br' oninput='setBr(this.value)'>
            <div id='bar' class='slider-bar'></div>
            <div class='slider-text'><span>BRIGHTNESS</span><span id='brtxt'>100%</span></div>
        </div>
    </div>
</div>

<script>
function toggleMenu() { document.getElementById("sidePanel").classList.toggle("open"); }
function tgInd(){ fetch('/toggleIndicator').then(() => { setTimeout(up, 80); }); }
function tg(x){ fetch('/toggle'+x).then(() => { setTimeout(up, 80); }); }
function tgSignalLoss() { fetch('/toggleSignalLoss').then(() => { setTimeout(up, 80); }); }
function tgPin3Cut() { fetch('/togglePin3Cut').then(() => { setTimeout(up, 80); }); }

function changeBackStyle(v) { fetch('/setBackPattern?v=' + v).then(() => { setTimeout(up, 80); }); }
function changeFRStyle(v) { fetch('/setFRPattern?v=' + v).then(() => { setTimeout(up, 80); }); }

function saveSpeeds() {
    var bs  = document.getElementById('backSpeedInput').value;
    var frs = document.getElementById('frSpeedInput').value;
    var slt = document.getElementById('signalLossInput').value;
    
    if(bs !== "" && frs !== "" && slt !== "") {
        fetch('/setPatternSpeed?bs=' + bs + '&frs=' + frs + '&slt=' + slt)
        .then(r => {
            if(r.ok) {
                alert("Configuration Saved!");
                up();
            } else {
                alert("Save failed!");
            }
        });
    } else {
        alert("Please fill all fields!");
    }
}

function st(id,v){ document.getElementById(id).className = v ? 'logo on' : 'logo off'; }

function updateSliderColor(v) {
    var bar = document.getElementById('bar');
    if (v < 40) { bar.style.backgroundColor = '#10b981'; } 
    else if (v >= 40 && v < 75) { bar.style.backgroundColor = '#eab308'; } 
    else { bar.style.backgroundColor = '#ef4444'; }
}

function setBr(v){
    document.getElementById('brtxt').innerHTML = v + '%';
    document.getElementById('bar').style.width = v + '%';
    updateSliderColor(v);
    fetch('/brightness?v=' + v);
}

function up(){
    fetch('/status?t=' + new Date().getTime()).then(r=>r.json()).then(d=>{
        st('b_ind',d.ind); st('b2',d.r2); st('b4',d.r4); st('b5',d.r5); st('b7',d.lb);
        document.getElementById('sig').className = d.sig ? 'led ledon' : 'led';
        
        if(document.activeElement.id !== 'br') {
            document.getElementById('br').value = d.br;
            document.getElementById('brtxt').innerHTML = d.br + '%';
            document.getElementById('bar').style.width = d.br + '%';
            updateSliderColor(d.br);
        }
        
        var aoBtn = document.getElementById('aoBtn');
        aoBtn.className = d.ao ? 'menu-btn active' : 'menu-btn';
        aoBtn.textContent = d.ao ? "Signal Loss Indicate ON" : "Signal Loss Indicate OFF";

        var p3cBtn = document.getElementById('p3cBtn');
        p3cBtn.className = d.p3c ? 'menu-btn active' : 'menu-btn';
        p3cBtn.textContent = d.p3c ? "Back Upper Light ON" : "Back Upper Light OFF";

        document.getElementById('backPatternSelect').value = d.bp;
        document.getElementById('frPatternSelect').value = d.fr;
        
        if(document.activeElement.id !== 'backSpeedInput') document.getElementById('backSpeedInput').value = d.bs;
        if(document.activeElement.id !== 'frSpeedInput') document.getElementById('frSpeedInput').value = d.frs;
        if(document.activeElement.id !== 'signalLossInput') document.getElementById('signalLossInput').value = d.slt;
    }).catch(err => console.log("Sync error"));
}
setInterval(up,1000);
up();
</script>
</body>
</html>
)====";
    server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server.send(200, "text/html", html);
}

// ====================================================================
// SETUP
// ====================================================================
void setup(){
    Serial.begin(115200);
    EEPROM.begin(128); 

    pinMode(SIGNAL_PIN,     INPUT_PULLDOWN);
    pinMode(SWITCH_PIN_1,   INPUT_PULLDOWN);
    pinMode(SWITCH_PIN_4,   INPUT_PULLDOWN);
    pinMode(SWITCH_PIN_2_3, INPUT_PULLDOWN);
    pinMode(SWITCH_PIN_8,   INPUT_PULLDOWN);

    pinMode(RELAY1,         OUTPUT);
    pinMode(RELAY2,         OUTPUT);
    pinMode(RELAY3,         OUTPUT);
    pinMode(RELAY4_PIN,     OUTPUT); 
    pinMode(BUZZER_PIN,     OUTPUT); 
    pinMode(RELAY_LOW_BEAM, OUTPUT); 

    ledcAttach(LEDPIN, PWM_FREQ, PWM_RESOLUTION);

    loadState();

    // ---------------- Power-On Startup Check Sequence ----------------
    // ১. পিন ২, ৩ + ৭ একসাথে অন -> অফ
    // ২. পিন ১, ৪ একসাথে অন -> অফ
    // ৩. পিন ১, ২, ৩, ৪ + ৭ সবকটি একসাথে অন -> অফ
    writeSafePWM(map(brightness, 0, 100, 0, 255));
    setRelayPin(RELAY_LOW_BEAM, false);

    struct BootStep {
        bool p1_4;
        bool p2_3_7;
        unsigned long duration;
    };

    const BootStep bootSeq[] = {
        {false, true,  300}, // ধাপ ১: ২, ৩ ও ৭ অন
        {false, false, 150}, // সব অফ
        {true,  false, 300}, // ধাপ ২: ১ ও ৪ অন
        {false, false, 150}, // সব অফ
        {true,  true,  600}, // ধাপ ৩: ১, ২, ৩, ৪ ও ৭ একসাথে অন
        {false, false, 100}  // সব অফ (স্বাভাবিক অবস্থায় ফেরার আগে)
    };
    const int BOOT_STEPS = sizeof(bootSeq) / sizeof(bootSeq[0]);

    for (int i = 0; i < BOOT_STEPS; i++) {
        pin1LogicalOn = bootSeq[i].p1_4;
        pin4LogicalOn = bootSeq[i].p1_4;
        pin2LogicalOn = bootSeq[i].p2_3_7;
        pin3LogicalOn = bootSeq[i].p2_3_7;
        setRelayPin(BUZZER_PIN, bootSeq[i].p2_3_7);

        unsigned long stepStart = millis();
        while (millis() - stepStart < bootSeq[i].duration) {
            update60HzComplementaryOutputs(); // প্রতিটি ধাপেই 60Hz বজায় থাকবে
        }
    }

    // সিকোয়েন্স শেষে সব বন্ধ করে স্বাভাবিক অবস্থায় ফেরা
    pin1LogicalOn = false;
    pin2LogicalOn = false;
    pin3LogicalOn = false;
    pin4LogicalOn = false;
    setRelayPin(BUZZER_PIN, false);
    update60HzComplementaryOutputs();
    // -----------------------------------------------------------------

    lastAnyInputMillis = millis();
    applyRelays();

    WiFi.begin(ssid, password);

    while(WiFi.status() != WL_CONNECTED){
        update60HzComplementaryOutputs();
        runPattern();
        checkSignal();
        checkSignalLossAlert();
        delay(1);
    }

    server.on("/", handleRoot);
    server.on("/toggleIndicator", toggleBikeIndicator);
    server.on("/toggle2", toggleRelay2);
    server.on("/toggle4", toggleRelay4);
    server.on("/toggle5", toggleRelay5);
    server.on("/toggle7", toggleLowBeam); 
    server.on("/toggleSignalLoss", toggleSignalLoss); 
    server.on("/togglePin3Cut", togglePin3Cut); 
    server.on("/setBackPattern", setBackPatternRoute);   
    server.on("/setFRPattern", setFrontRearPatternRoute); 
    server.on("/setPatternSpeed", setPatternSpeedConfig); 
    server.on("/status", sendStatus);
    server.on("/brightness", setBrightness);

    server.begin();
}

// ====================================================================
// LOOP
// ====================================================================
void loop(){
    update60HzComplementaryOutputs(); 
    runPattern();
    checkSignal();
    checkSignalLossAlert();
    applyRelays(); 
    server.handleClient();
}
