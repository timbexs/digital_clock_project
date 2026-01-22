#include <Wire.h>
#include <RTClib.h>

// 7段数码管段码 (共阳极)
// 数码管显示数字0-9和熄灭的段码
const byte digitMap[11] = {
  0xC0, // 0
  0xF9, // 1
  0xA4, // 2
  0xB0, // 3
  0x99, // 4
  0x92, // 5
  0x82, // 6
  0xF8, // 7
  0x80, // 8
  0x90, // 9
  0xFF  // 熄灭
};

// 段选引脚 (A-G, DP)
const int segmentPins[8] = {2, 3, 4, 5, 6, 7, 8, 9};
// 位选引脚 (DIG1-DIG4)
const int digitPins[4] = {10, 11, 12, 13};

// 按键引脚
const int modeButton = A0;
const int upButton = A1;
const int downButton = A2;

// RTC对象
RTC_DS1307 rtc;

// 显示数据
byte displayData[4] = {10, 10, 10, 10}; // 初始化为熄灭
int brightness = 5; // 亮度等级 (0-10)
bool is24Hour = true; // 24小时制标志

// 模式: 0-正常显示, 1-设置小时, 2-设置分钟, 3-设置秒
int editMode = 0;
unsigned long lastButtonPress = 0;
const unsigned long editTimeout = 5000; // 5秒无操作退出编辑模式

// 时间变量
int currentHour = 0, currentMinute = 0, currentSecond = 0;

void setup() {
  // 初始化串口
  Serial.begin(9600);

  // 初始化段选引脚
  for (int i = 0; i < 8; i++) {
    pinMode(segmentPins[i], OUTPUT);
  }

  // 初始化位选引脚
  for (int i = 0; i < 4; i++) {
    pinMode(digitPins[i], OUTPUT);
  }

  // 初始化按键引脚，使用上拉电阻
  pinMode(modeButton, INPUT_PULLUP);
  pinMode(upButton, INPUT_PULLUP);
  pinMode(downButton, INPUT_PULLUP);

  // 初始化RTC
  if (!rtc.begin()) {
    Serial.println("无法找到RTC模块");
    while (1);
  }

  if (!rtc.isrunning()) {
    Serial.println("RTC未运行，设置时间为编译时间");
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }

  // 设置定时器中断用于显示刷新 (约200Hz)
  noInterrupts();
  TCCR1A = 0;
  TCCR1B = 0;
  TCNT1 = 0;
  OCR1A = 624; // 16MHz / (256 * 100Hz) - 1
  TCCR1B |= (1 << WGM12);
  TCCR1B |= (1 << CS12);
  TIMSK1 |= (1 << OCIE1A);
  interrupts();

  Serial.println("数字时钟初始化完成");
}

// 定时器1中断服务程序 - 刷新显示
ISR(TIMER1_COMPA_vect) {
  static int currentDigit = 0;
  static unsigned long lastRefresh = 0;

  // 关闭当前位
  digitalWrite(digitPins[currentDigit], HIGH);

  // 切换到下一位
  currentDigit = (currentDigit + 1) % 4;

  // 设置段码
  byte digitValue = displayData[currentDigit];
  for (int i = 0; i < 8; i++) {
    digitalWrite(segmentPins[i], (digitValue & (1 << i)) ? LOW : HIGH);
  }

  // 打开当前位
  digitalWrite(digitPins[currentDigit], LOW);
}

void loop() {
  // 读取当前时间
  DateTime now = rtc.now();

  if (editMode == 0) {
    // 正常显示模式
    currentHour = now.hour();
    currentMinute = now.minute();
    currentSecond = now.second();
  } else {
    // 编辑模式
    if (millis() - lastButtonPress > editTimeout) {
      editMode = 0; // 超时退出编辑模式
    }
  }

  // 更新显示数据
  updateDisplay();

  // 处理按键
  handleButtons();

  delay(10);
}

void updateDisplay() {
  int displayHour = currentHour;

  // 12小时制转换
  if (!is24Hour) {
    displayHour = currentHour % 12;
    if (displayHour == 0) displayHour = 12;
  }

  // 格式化显示数据
  // 位0: 小时十位
  displayData[0] = (displayHour >= 10) ? (displayHour / 10) : 10;
  // 位1: 小时个位
  displayData[1] = displayHour % 10;
  // 位2: 分钟十位
  displayData[2] = currentMinute / 10;
  // 位3: 分钟个位
  displayData[3] = currentMinute % 10;

  // 闪烁效果（在编辑模式下闪烁正在设置的位）
  if (editMode > 0 && (millis() % 1000 < 500)) {
    if (editMode == 1) {
      displayData[0] = displayData[1] = 10; // 闪烁小时位
    } else if (editMode == 2) {
      displayData[2] = displayData[3] = 10; // 闪烁分钟位
    } else if (editMode == 3) {
      // 秒编辑时闪烁冒号
    }
  }
}

void handleButtons() {
  // 模式按钮（短按切换编辑模式，长按切换12/24小时制）
  if (digitalRead(modeButton) == LOW) {
    delay(50); // 消抖
    if (digitalRead(modeButton) == LOW) {
      unsigned long pressTime = millis();
      while (digitalRead(modeButton) == LOW && millis() - pressTime < 1000);
      if (millis() - pressTime >= 1000) {
        // 长按：切换12/24小时制
        is24Hour = !is24Hour;
        Serial.print("切换到");
        Serial.println(is24Hour ? "24小时制" : "12小时制");
      } else {
        // 短按：切换编辑模式
        editMode = (editMode + 1) % 4;
        lastButtonPress = millis();
        Serial.print("编辑模式: ");
        Serial.println(editMode);
      }
      delay(200); // 防止重复触发
    }
  }

  // 增加按钮
  if (digitalRead(upButton) == LOW) {
    delay(50);
    if (digitalRead(upButton) == LOW) {
      adjustTime(1);
      lastButtonPress = millis();
      while (digitalRead(upButton) == LOW); // 等待释放
      delay(50);
    }
  }

  // 减少按钮
  if (digitalRead(downButton) == LOW) {
    delay(50);
    if (digitalRead(downButton) == LOW) {
      adjustTime(-1);
      lastButtonPress = millis();
      while (digitalRead(downButton) == LOW); // 等待释放
      delay(50);
    }
  }
}

void adjustTime(int delta) {
  if (editMode == 0) return;

  if (editMode == 1) {
    // 调整小时
    currentHour = (currentHour + delta + 24) % 24;
  } else if (editMode == 2) {
    // 调整分钟
    currentMinute = (currentMinute + delta + 60) % 60;
    currentSecond = 0; // 调整分钟时秒清零
  } else if (editMode == 3) {
    // 调整秒
    currentSecond = (currentSecond + delta + 60) % 60;
  }

  // 更新RTC时间
  if (editMode > 0) {
    DateTime now = rtc.now();
    rtc.adjust(DateTime(now.year(), now.month(), now.day(),
                       currentHour, currentMinute, currentSecond));
  }

  Serial.print("时间调整: ");
  Serial.print(currentHour);
  Serial.print(":");
  Serial.print(currentMinute);
  Serial.print(":");
  Serial.println(currentSecond);
}
