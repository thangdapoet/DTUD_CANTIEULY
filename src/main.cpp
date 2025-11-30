#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ================== LCD ==================
LiquidCrystal_I2C lcd(0x27, 20, 4);   // Địa chỉ 0x27, LCD 20x4

// ================== ADS1232 PIN ==================
#define ADS_DOUT   19   // DRDY/DOUT
#define ADS_SCLK   18   // Serial Clock
#define ADS_PDWN   5    // Power down / reset
#define ADS_SPEED  17   // 0 = 10SPS, 1 = 80SPS

// ================== BUTTON PIN ==================
#define BTN_CAL    14   // Nút hiệu chuẩn scale
#define BTN_TARE   27   // Nút reset 0 (tare)

// ================== ADC PARAM ==================
const float VREF = 3.3;       // Vref ADS1232
const int   PGA  = 128;       // Gain nội, chỉnh theo jumper GAIN0/GAIN1
const long  ADC_FULL_SCALE = 1L << 23;  // 2^23 (24-bit signed)

// ======= KHỐI LƯỢNG CHUẨN DÙNG KHI CALIB SCALE =======
const float CAL_KNOWN_WEIGHT_KG = 1.0f;   // chỉnh lại nếu dùng quả 0.5kg, 2kg,...

// ================== CALIB VARIABLES ==================
long  adcOffset        = 0;    // offset do mạch gây ra (không tải)
float scaleKgPerCode   = 0.0f; // kg / code sau khi calib scale
long  tareOffsetCodes  = 0;    // offset do nút TARE (ví dụ để trừ trọng lượng ly)

// ================== TRẠNG THÁI HỆ THỐNG ==================
enum State {
  STATE_ZERO_PROMPT,      // Nhắc người dùng bỏ hết vật
  STATE_ZERO_MEASURE,     // Đo offset zero
  STATE_NORMAL,           // Cân bình thường
  STATE_CAL_PLACE_WEIGHT, // Nhắc đặt vật chuẩn
  STATE_CAL_MEASURE       // Đo để calib scale
};

State currentState = STATE_ZERO_PROMPT;
unsigned long stateStartMillis = 0;

// ================== HÀM ĐỌC NÚT NHẤN ==================
bool isButtonPressed(uint8_t pin) {
  // Input pull-up: nhấn = LOW
  if (digitalRead(pin) == LOW) {
    delay(30); // debounce đơn giản
    if (digitalRead(pin) == LOW) {
      return true;
    }
  }
  return false;
}

// ================== ADS1232: ĐỌC 24-BIT RAW ==================
long ads1232ReadRaw() {
  // 1. Đợi DRDY/DOUT xuống LOW (dữ liệu sẵn sàng)
  while (digitalRead(ADS_DOUT) == HIGH) {
    // có thể thêm timeout nếu muốn
  }

  long value = 0;

  // 2. Clock 24 bit, MSB trước
  for (int i = 0; i < 24; i++) {
    digitalWrite(ADS_SCLK, HIGH);
    delayMicroseconds(1);
    value = (value << 1) | digitalRead(ADS_DOUT);
    digitalWrite(ADS_SCLK, LOW);
    delayMicroseconds(1);
  }

  // 3. Sign-extend 24-bit signed lên 32-bit
  if (value & 0x800000) {   // nếu bit 23 = 1 (số âm)
    value |= 0xFF000000;    // set các bit 31..24
  }

  // 4. Thêm 1 xung clock để hoàn tất chu kỳ
  digitalWrite(ADS_SCLK, HIGH);
  delayMicroseconds(1);
  digitalWrite(ADS_SCLK, LOW);

  return value;
}

// Đọc trung bình N mẫu để giảm nhiễu
long ads1232ReadAverage(int N) {
  long sum = 0;
  for (int i = 0; i < N; i++) {
    sum += ads1232ReadRaw();
  }
  return sum / N;
}

// Chuyển code ADC → điện áp
float adcCodeToVoltage(long code) {
  return ( (float)code / (float)ADC_FULL_SCALE ) * (VREF / (float)PGA);
}

// ================== HIỆU CHUẨN OFFSET (ZERO) ==================
void doZeroCalibration() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Dang do ZERO...");
  lcd.setCursor(0, 1);
  lcd.print("Khong dat vat len");

  // Đọc trung bình 20 mẫu khi không tải
  adcOffset = ads1232ReadAverage(20);

  // Sau khi đo xong, tare = 0
  tareOffsetCodes = 0;

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("ZERO xong");
  lcd.setCursor(0, 1);
  lcd.print("ADC offset OK");
  delay(1500);
}

// ================== HIỆU CHUẨN SCALE ==================
void doScaleCalibration() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Do SCALE...");

  lcd.setCursor(0, 1);
  lcd.print("Dat ");
  lcd.print(CAL_KNOWN_WEIGHT_KG, 3);
  lcd.print(" kg len can");

  lcd.setCursor(0, 2);
  lcd.print("Dung lai tay!");

  // Cho thoi gian de nguoi dung dat vat (3 giay)
  delay(3000);

  lcd.setCursor(0, 3);
  lcd.print("Dang do...");

  long adcWithWeight = ads1232ReadAverage(20);
  long diff = adcWithWeight - adcOffset;

  if (diff == 0) {
    // Tranh chia 0
    scaleKgPerCode = 0.0f;
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("SCALE ERROR");
    lcd.setCursor(0, 1);
    lcd.print("Khong thay doi ADC");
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

// ================== TARE (RESET VỀ 0) ==================
void doTare() {
  // Lấy code sau khi đã trừ offset phần cứng
  long raw = ads1232ReadAverage(10);
  long codeNoOffset = raw - adcOffset;
  tareOffsetCodes = codeNoOffset;  // Vật hiện tại sẽ trở thành 0 kg

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("TARE xong");
  lcd.setCursor(0, 1);
  lcd.print("Can ve 0");
  delay(800);
}

// ================== HIỂN THỊ CÂN BÌNH THƯỜNG ==================
void showNormalScreen(float weightKg, bool scaleValid) {
  lcd.setCursor(0, 0);
  lcd.print("CAN DIEN TU 0-1kg ");

  lcd.setCursor(0, 1);
  lcd.print("Khoi luong:        ");
  lcd.setCursor(12, 1);
  if (scaleValid) {
    lcd.print(weightKg, 4);   // 4 chu so thap phan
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

// ================== SETUP ==================
void setup() {
  // LCD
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
      if (millis() - stateStartMillis > 3000) {
        currentState = STATE_ZERO_MEASURE;
      }
      break;

    case STATE_ZERO_MEASURE:
      doZeroCalibration();
      currentState = STATE_NORMAL;
      stateStartMillis = millis();
      break;

    case STATE_NORMAL: {
      // Đọc ADC, tính khối lượng (nếu đã có scale)
      long raw = ads1232ReadRaw();
      long codeNoOffset = raw - adcOffset;
      long codeNet = codeNoOffset - tareOffsetCodes;

      float weight = 0.0f;
      bool scaleValid = (scaleKgPerCode != 0.0f);

      if (scaleValid) {
        weight = codeNet * scaleKgPerCode;
      }

      showNormalScreen(weight, scaleValid);

      // Xử lý nút CAL → calib scale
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

      // Xử lý nút TARE → reset về 0
      if (isButtonPressed(BTN_TARE)) {
        doTare();
      }

      delay(100); // tần số cập nhật ~10Hz
      break;
    }

    case STATE_CAL_PLACE_WEIGHT:
      // Chuyển ngay sang đo scale (ben trong co delay huong dan)
      currentState = STATE_CAL_MEASURE;
      break;

    case STATE_CAL_MEASURE:
      doScaleCalibration();
      currentState = STATE_NORMAL;
      stateStartMillis = millis();
      break;
  }
}
