// 손목 진동 만보기 | ESP32-C3 SuperMini (4 MB), 128x64 I2C SSD1306
#include <Arduino.h>
#include <HWCDC.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <esp_timer.h>

constexpr uint8_t SENSOR_PIN = 3;  // DO, 3.3V 디지털 입력
constexpr uint8_t BUTTON_PIN = 4;  // 버튼 반대쪽은 GND
constexpr uint8_t MOTOR_PIN = 5;   // 모터 드라이버의 신호 입력
constexpr uint8_t BUZZER_PIN = 10;
constexpr uint8_t OLED_SDA_PIN = 6;
constexpr uint8_t OLED_SCL_PIN = 7;
constexpr uint8_t OLED_ADDRESS = 0x3C;
constexpr int SENSOR_EDGE = FALLING;  // 감지 시 HIGH인 센서는 RISING
constexpr uint8_t MOTOR_ON = HIGH;
constexpr uint8_t BUZZER_ON = HIGH;
constexpr bool PASSIVE_BUZZER = false;  // 수동 피에조는 true (2 kHz)

constexpr uint32_t ALARM_COUNT = 10;
constexpr uint16_t SENSOR_GAP_MS = 120;  // 마지막으로 센 펄스부터 다음 카운트까지의 최소 간격
constexpr uint16_t BUTTON_DEBOUNCE_MS = 30;
constexpr uint16_t FRAME_MS = 75;
constexpr uint16_t OLED_TRANSFER_TIMEOUT_MS = 10;
constexpr uint32_t OLED_CLOCK_HZ = 400000;
constexpr uint16_t OLED_RETRY_MS = 500;
constexpr uint16_t GAUGE_BOOST_MS = 650;  // 한 번 감지할 때 채워지는 양
constexpr uint16_t GAUGE_FULL_MS = 2400;  // 가득 찬 막대가 비는 시간
constexpr uint32_t DEBUG_INTERVAL_MS = 2000;

// SuperMini의 USB 커넥터로 출력한다. 개발 도구에서 CDC On Boot를 꺼도 같다.
#if ARDUINO_USB_CDC_ON_BOOT
HWCDC &debugUsb = Serial;
#else
HWCDC debugUsb;
#endif

U8G2_SSD1306_128X64_NONAME_1_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
enum class State { Idle, Working, Alarm };
State state = State::Idle;

portMUX_TYPE inputMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool countingEnabled = false;
volatile uint32_t pulseCount = 0;
int64_t lastCountedUs = 0;
volatile uint32_t rawEdges = 0;  // 대기 중에도 집계하는 진단용 센서 에지

volatile bool rawButtonDown = false;
volatile bool stableButtonDown = false;
volatile bool pressPending = false;
volatile uint32_t buttonChangedMs = 0;
uint32_t workSeconds = 0;
uint32_t secondAnchorMs = 0;
uint32_t previousUpdateMs = 0;
uint32_t lastFrameMs = 0;
bool displayFault = false;
uint32_t count = 0;
uint16_t gaugeMs = 0;

void ARDUINO_ISR_ATTR onVibration() {
  portENTER_CRITICAL_ISR(&inputMux);
  rawEdges = rawEdges + 1;
  if (countingEnabled && pulseCount < ALARM_COUNT) {
    const int64_t nowUs = esp_timer_get_time();
    if (pulseCount == 0 || nowUs - lastCountedUs >= SENSOR_GAP_MS * 1000LL) {
      lastCountedUs = nowUs;
      pulseCount = pulseCount + 1;
    }
  }
  portEXIT_CRITICAL_ISR(&inputMux);
}

void resetSensor(bool enable) {
  portENTER_CRITICAL(&inputMux);
  countingEnabled = enable;
  pulseCount = 0;
  portEXIT_CRITICAL(&inputMux);
}

uint32_t readSensorCount() {
  portENTER_CRITICAL(&inputMux);
  const uint32_t snapshot = pulseCount;
  portEXIT_CRITICAL(&inputMux);
  return snapshot;
}

void logStatus(const char *event) {
  portENTER_CRITICAL(&inputMux);
  const uint32_t edges = rawEdges;
  portEXIT_CRITICAL(&inputMux);
  const char *mode = state == State::Idle ? "IDLE" : state == State::Working ? "WORK" : "ALARM";
  char line[160];
  const int length = snprintf(line, sizeof(line),
      "[%lu] %s state=%s count=%lu work_s=%lu edges=%lu DO=%d BTN=%d alarm=%u oled=%s\r\n",
      (unsigned long)millis(), event, mode, (unsigned long)count, (unsigned long)workSeconds,
      (unsigned long)edges, digitalRead(SENSOR_PIN), digitalRead(BUTTON_PIN),
      (unsigned)(state == State::Alarm), displayFault ? "FAULT" : "OK");
  if (length > 0 && (size_t)length < sizeof(line) && debugUsb.availableForWrite() >= length) {
    debugUsb.write(line, length);
  }
}

// GPIO4의 두 에지와 메인 루프에서 호출한다. OLED 갱신 도중 끝난 누름도 기억한다.
void ARDUINO_ISR_ATTR sampleButton() {
  const uint32_t now = millis();
  const bool down = digitalRead(BUTTON_PIN) == LOW;
  if (rawButtonDown != stableButtonDown && now - buttonChangedMs >= BUTTON_DEBOUNCE_MS) {
    stableButtonDown = rawButtonDown;
    if (stableButtonDown) pressPending = true;
  }
  if (down != rawButtonDown) {
    rawButtonDown = down;
    buttonChangedMs = now;
  }
}

void ARDUINO_ISR_ATTR onButtonChange() {
  portENTER_CRITICAL_ISR(&inputMux);
  sampleButton();
  portEXIT_CRITICAL_ISR(&inputMux);
}

bool buttonPressed() {
  portENTER_CRITICAL(&inputMux);
  sampleButton();
  const bool pressed = pressPending;
  pressPending = false;
  portEXIT_CRITICAL(&inputMux);
  return pressed;
}

void setAlarm(bool on) {
  digitalWrite(MOTOR_PIN, on ? MOTOR_ON : !MOTOR_ON);
  if (PASSIVE_BUZZER) {
    if (on) tone(BUZZER_PIN, 2000);
    else noTone(BUZZER_PIN);
  } else {
    digitalWrite(BUZZER_PIN, on ? BUZZER_ON : !BUZZER_ON);
  }
}

void toggleSession(uint32_t now) {
  const bool start = state == State::Idle;
  resetSensor(start);
  setAlarm(false);
  count = 0;
  gaugeMs = 0;
  workSeconds = 0;
  secondAnchorMs = now;
  previousUpdateMs = now;
  state = start ? State::Working : State::Idle;
}

void updateSession(uint32_t now) {
  const uint32_t seconds = (now - secondAnchorMs) / 1000;
  workSeconds += seconds;
  secondAnchorMs += seconds * 1000;

  if (state != State::Working) return;
  const uint32_t previousCount = count;
  count = readSensorCount();
  if (count == ALARM_COUNT) {
    state = State::Alarm;
    setAlarm(true);
    return;
  }
  const uint32_t elapsed = now - previousUpdateMs;
  gaugeMs = elapsed >= gaugeMs ? 0 : gaugeMs - elapsed;
  const uint32_t boosted = gaugeMs + (count - previousCount) * GAUGE_BOOST_MS;
  gaugeMs = boosted < GAUGE_FULL_MS ? boosted : GAUGE_FULL_MS;
  previousUpdateMs = now;
}

// U8g2 기본 전송기는 Wire의 오류 코드를 버리므로 전송 종료 시 직접 확인한다.
uint8_t oledTransfer(u8x8_t *display, uint8_t message, uint8_t size, void *data) {
  if (displayFault) return 0;
  if (message == U8X8_MSG_BYTE_INIT) {
    displayFault = !Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN, OLED_CLOCK_HZ);
    return !displayFault;
  }
  if (message == U8X8_MSG_BYTE_END_TRANSFER) {
    displayFault = Wire.endTransmission() != 0;
    return !displayFault;
  }
  return u8x8_byte_arduino_hw_i2c(display, message, size, data);
}

void drawScreen() {
  char countText[11];
  char timeText[16];
  snprintf(countText, sizeof(countText), "%lu", (unsigned long)count);
  snprintf(timeText, sizeof(timeText), "%02lu:%02u:%02u",
             workSeconds / 3600UL, (unsigned)(workSeconds / 60 % 60),
             (unsigned)(workSeconds % 60));

  oled.firstPage();
  do {
    if (state == State::Idle) {
      oled.setFont(u8g2_font_helvB18_tr);
      oled.drawStr((128 - oled.getStrWidth("ready")) / 2, 40, "ready");
      continue;
    }

    const bool alarm = state == State::Alarm;
    if (alarm) {
      oled.setFont(u8g2_font_helvB12_tr);
      oled.drawStr((128 - oled.getStrWidth("take a rest")) / 2, 15, "take a rest");
    }
    const uint8_t countY = alarm ? 36 : 18;
    oled.setFont(u8g2_font_6x10_tr);
    oled.drawStr(2, countY, alarm ? "count:" : "count");
    oled.setFont(u8g2_font_helvB12_tr);
    oled.drawStr(126 - oled.getStrWidth(countText), countY, countText);

    oled.setFont(u8g2_font_6x10_tr);
    oled.drawStr(2, alarm ? 49 : 32, "work uptime");
    oled.drawStr(2, alarm ? 62 : 45, timeText);
    if (!alarm) {
      oled.drawFrame(2, 52, 124, 10);
      const uint8_t fill = (uint32_t)gaugeMs * 120 / GAUGE_FULL_MS;
      if (fill > 0) oled.drawBox(4, 54, fill, 6);
    }
  } while (oled.nextPage() && !displayFault);
}

void setup() {
  pinMode(MOTOR_PIN, OUTPUT);
  digitalWrite(MOTOR_PIN, !MOTOR_ON);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, PASSIVE_BUZZER ? LOW : !BUZZER_ON);
  debugUsb.begin(115200);
  debugUsb.setTxTimeoutMs(0);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  rawButtonDown = digitalRead(BUTTON_PIN) == LOW;
  stableButtonDown = rawButtonDown;
  attachInterrupt(BUTTON_PIN, onButtonChange, CHANGE);
  pinMode(SENSOR_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(SENSOR_PIN), onVibration, SENSOR_EDGE);
  oled.setI2CAddress(OLED_ADDRESS << 1);
  oled.setBusClock(OLED_CLOCK_HZ);
  Wire.setTimeOut(OLED_TRANSFER_TIMEOUT_MS);
  oled.getU8x8()->byte_cb = oledTransfer;
  oled.begin();
  if (!displayFault) drawScreen();
  lastFrameMs = millis();
  logStatus("boot");
}

void loop() {
  delay(1);  // 입력 에지는 인터럽트로 수집하고, 대기 중에는 CPU를 양보한다.
  const uint32_t now = millis();
  const State previousState = state;
  const uint32_t previousCount = count;
  const uint32_t previousSeconds = workSeconds;
  const bool pressed = buttonPressed();
  if (pressed) toggleSession(now);
  if (state != State::Idle) updateSession(now);

  static uint32_t lastStatusMs = 0;
  static bool lastOledFault = false;
  if (pressed) logStatus(state == State::Idle ? "button_stop" : "button_start");
  else if (state != previousState) logStatus("alarm_on");
  else if (count != previousCount) logStatus("vibration");
  if (displayFault != lastOledFault) {
    logStatus(displayFault ? "oled_fault" : "oled_recovered");
    lastOledFault = displayFault;
  }
  if (now - lastStatusMs >= DEBUG_INTERVAL_MS) {
    logStatus("status");
    lastStatusMs = now;
  }

  if (displayFault) {
    if (now - lastFrameMs < OLED_RETRY_MS) return;
    lastFrameMs = now;
    Wire.end();
    if (!Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN, OLED_CLOCK_HZ)) return;
    Wire.beginTransmission(OLED_ADDRESS);
    if (Wire.endTransmission() != 0) return;
    displayFault = false;
    oled.initDisplay();
    oled.setPowerSave(0);
  } else {
    const bool workingFrame = state == State::Working && now - lastFrameMs >= FRAME_MS;
    const bool alarmChanged = state == State::Alarm && workSeconds != previousSeconds;
    if (state == previousState && !workingFrame && !alarmChanged) return;
  }
  if (!displayFault) drawScreen();
  lastFrameMs = millis();
}
