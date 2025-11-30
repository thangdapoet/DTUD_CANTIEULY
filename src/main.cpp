#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C lcd(0x27, 20, 4);   


#define ADS_DOUT   19   // DRDY/DOUT
#define ADS_SCLK   18   // Serial Clock
#define ADS_PDWN   5    // Power down / reset
#define ADS_SPEED  17   // 0 = 10SPS, 1 = 80SPS


#define BTN_CAL    14   // nut scale
#define BTN_TARE   27   // reset 0 


const float VREF = 3.3;       // Vref ADS1232
const int   PGA  = 128;       // Gain nội, chỉnh theo jumper GAIN0/GAIN1
const long  ADC_FULL_SCALE = 1L << 23;  // 2^23 (24-bit signed)


const float CAL_KNOWN_WEIGHT_KG = 1.0f;   // chinh lai sau

long  adcOffset        = 0;    // offset do mach gay ra khi khong co tai
float scaleKgPerCode   = 0.0f; // kg / code sau khi calib scale
long  tareOffsetCodes  = 0;    // offset do nut 27 (de reset 0)


enum State {
  STATE_ZERO_PROMPT,      // doi 5s
  STATE_ZERO_MEASURE,     // do offset zero
  STATE_NORMAL,           // che do can binh thuong
  STATE_CAL_PLACE_WEIGHT, // nhac dat vat chuan
  STATE_CAL_MEASURE       // calib he so scale
};

State currentState = STATE_ZERO_PROMPT; 
unsigned long stateStartMillis = 0;

bool isButtonPressed(uint8_t pin) {

  if (digitalRead(pin) == LOW) {
    delay(30); 
    if (digitalRead(pin) == LOW) {
      return true;
    }
  }
  return false;
}

long ads1232ReadRaw() {
  while (digitalRead(ADS_DOUT) == HIGH) {
  }
  long value = 0;
  for (int i = 0; i < 24; i++) {
    digitalWrite(ADS_SCLK, HIGH);
    delayMicroseconds(1);
    value = (value << 1) | digitalRead(ADS_DOUT);
    digitalWrite(ADS_SCLK, LOW);
    delayMicroseconds(1);
  }

  if (value & 0x800000) {   
    value |= 0xFF000000;   
  }
  digitalWrite(ADS_SCLK, HIGH);
  delayMicroseconds(1);
  digitalWrite(ADS_SCLK, LOW);

  return value;
}
//doc N mau de giam nhieu
long scaleAverage(int N) {
  long sum = 0;
  for (int i = 0; i < N; i++) {
    sum += ads1232ReadRaw();
  }
  return sum / N;
}

// Chuyển code ADC → điện áp
float adcToVol(long code) {
  return ( (float)code / (float)ADC_FULL_SCALE ) * (VREF / (float)PGA);
}

void doZeroCalibration() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Dang do ZERO...");
  lcd.setCursor(0, 1);
  lcd.print("Khong dat vat len");

  adcOffset = scaleAverage(20);

  tareOffsetCodes = 0;
  
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("ZERO xong");
  lcd.setCursor(0, 1);
  lcd.print("ADC offset OK");
  delay(1500);
}

void doScaleCalibration() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Do SCALE...");

  lcd.setCursor(0, 1);
  lcd.print("Dat ");
  lcd.print(CAL_KNOWN_WEIGHT_KG, 3);
  lcd.print(" kg len can");

  

  delay(3000);

  lcd.setCursor(0, 2);
  lcd.print("Dang do...");

  long adcWithWeight = scaleAverage(20);
  long diff = adcWithWeight - adcOffset;

  if (diff == 0) {
    scaleKgPerCode = 0.0f;
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("SCALE ERROR");
    lcd.setCursor(0, 1);
    lcd.print("Khong co vat nao");
    lcd.setCursor(0, 2);
    lcd.print("duoc dat len can");
    delay(2000);
    return;
  }

  scaleKgPerCode = CAL_KNOWN_WEIGHT_KG / (float)diff;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("SCALE xong");
  lcd.setCursor(0, 1);
  lcd.print("Can san sang");
  delay(1500);
}


void doTare() {
 
  long raw = scaleAverage(10);
  long codeNoOffset = raw - adcOffset;
  tareOffsetCodes = codeNoOffset;  

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("TARE xong");
  lcd.setCursor(0, 1);
  lcd.print("Can ve 0");
  delay(800);
}


void showNormalScreen(float weightKg, bool scaleValid) {
  lcd.setCursor(0, 0);
  lcd.print("CAN DIEN TU 0-1kg ");

  lcd.setCursor(0, 1);
  lcd.print("Khoi luong:        ");
  lcd.setCursor(12, 1);
  if (scaleValid) {
    lcd.print(weightKg, 4);  
    lcd.print("kg");
  } else {
    lcd.print("---- kg");
  }

  lcd.setCursor(0, 2);
  if (!scaleValid) {
    lcd.print("Nhan CAL de calib ");
  } else {
    lcd.print("Nhan TARE de ve 0 ");
  }

  lcd.setCursor(0, 3);
  lcd.print("CAL=");
  lcd.print(digitalRead(BTN_CAL) == LOW ? "ON " : "OFF");
  lcd.print("  TARE=");
  lcd.print(digitalRead(BTN_TARE) == LOW ? "ON " : "OFF");
}


void setup() {

  Wire.begin();
  lcd.init();
  lcd.backlight();

  // ADS1232 pins
  pinMode(ADS_DOUT, INPUT);
  pinMode(ADS_SCLK, OUTPUT);
  pinMode(ADS_PDWN, OUTPUT);
  pinMode(ADS_SPEED, OUTPUT);

  // Buttons
  pinMode(BTN_CAL, INPUT_PULLUP);
  pinMode(BTN_TARE, INPUT_PULLUP);

  // Cấu hình ADS1232
  digitalWrite(ADS_PDWN, HIGH);  // normal operation
  digitalWrite(ADS_SPEED, LOW);  // 10 samples/s (it nhieu)

  // Reset ADS1232
  digitalWrite(ADS_PDWN, LOW);
  delay(10);
  digitalWrite(ADS_PDWN, HIGH);
  delay(100);

  // Bắt đầu bước ZERO
  currentState = STATE_ZERO_PROMPT;
  stateStartMillis = millis();

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Khoi dong...");
  lcd.setCursor(0, 1);
  lcd.print("Vui long bo het");
  lcd.setCursor(0, 2);
  lcd.print("vat tren can");
  lcd.setCursor(0, 3);
  lcd.print("Dang chuan ZERO");
}

// ================== LOOP ==================
void loop() {
  switch (currentState) {
    case STATE_ZERO_PROMPT:
      // Cho ~3s để nguoi dung bo het vat
      if (millis() - stateStartMillis > 5000) {
        currentState = STATE_ZERO_MEASURE;
      }
      break;

    case STATE_ZERO_MEASURE:
      doZeroCalibration();
      currentState = STATE_NORMAL;
      stateStartMillis = millis();
      break;

    case STATE_NORMAL: {

      long raw = ads1232ReadRaw();
      long codeNoOffset = raw - adcOffset;
      long codeNet = codeNoOffset - tareOffsetCodes;

      float weight = 0.0f;
      bool scaleValid = (scaleKgPerCode != 0.0f);

      if (scaleValid) {
        weight = codeNet * scaleKgPerCode;
      }

      showNormalScreen(weight, scaleValid);

    
      if (isButtonPressed(BTN_CAL)) {
        currentState = STATE_CAL_PLACE_WEIGHT;
        stateStartMillis = millis();
        lcd.clear();
        lcd.setCursor(0, 0);
        lcd.print("CAL SCALE");
        lcd.setCursor(0, 1);
        lcd.print("Nhan chi dan LCD");
        delay(500);
      }

  
      if (isButtonPressed(BTN_TARE)) {
        doTare();
      }

      delay(100); 
      break;
    }

    case STATE_CAL_PLACE_WEIGHT:
      currentState = STATE_CAL_MEASURE;
      break;

    case STATE_CAL_MEASURE:
      doScaleCalibration();
      currentState = STATE_NORMAL;
      stateStartMillis = millis();
      break;
  }
}
