/**
 * @file sketch_uaz_gbo_v016.ino (Часть 1 из 4)
 * @brief УЗ-газомер УАЗ Патриот v0.1.6 (Эталонный MIN-BASELINE из v0.1.3 + весь функционал v0.1.5)
 * @author Wit1974 & Бро
 */

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <HardwareSerial.h>
#include <math.h>

// === НАСТРОЙКИ ПЕРИФЕРИИ ===
U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
const int offset = 2;   
bool introDone = false; 

#define SENSOR_1_RX 7     // Левый датчик RX
#define SENSOR_1_TX 6     // Левый датчик TX (ЖЁЛТЫЙ ПРОВОД!)
#define SENSOR_2_RX 1     // Правый датчик RX (GPIO1)
#define SENSOR_2_TX 0     // Правый датчик TX (GPIO0 - ЖЁЛТЫЙ ПРОВОД!)
#define BUTTON_PIN 3      // Мульти-кнопка

// === ПАРАМЕТРЫ ФИЛЬТРАЦИИ И ГЕОМЕТРИИ ===
#define MAX_DIST 238                // Максимальная физическая высота бака (мм)
#define CALIBRATION_100_PERCENT 180 // Высота, принимаемая за 100% (мм)

const unsigned long HOLD_TIME_MS = 210000; // 3.5 минуты памяти при тепловом шторме
const float MAX_GROWTH_PERCENT = 2.0;      // Жёсткое табу на рост выше +2% от якоря минимума

// === ПЕРЕМЕННЫЕ СОСТОЯНИЯ И ЯКОРЯ MIN-BASELINE ===
int displayMode = 0;             // 0: %, 1: L (остаток), 2: мм, 3: ЗП (долив / MAX)
unsigned long btnTimer = 0;      
bool btnLastState = false;       
bool longPressTriggered = false; 
bool screenPowerSave = false;    // Флаг ночного режима (сна экрана)

int distLeft = 0; 
int distRight = 0;
int minBaselineLeft = 0;         // Железный якорь минимума ЛЕВОГО бака (из v0.1.3)
int minBaselineRight = 0;        // Железный якорь минимума ПРАВОГО бака (из v0.1.3)
int minBaselineTotal = 0;        // Железный якорь КОНЕЧНОГО результата (защита от перескока баков)

bool initLeft = false;    
bool initRight = false;   
bool initTotal = false;

int totalPercent = 0; 
int finalLitersDisplay = 0; 
int finalMmDisplay = 0;

// Переменные Hold-Time
unsigned long lastValidTime1 = 0; 
unsigned long lastValidTime2 = 0;
int lastValidRawLeft = 0;
int lastValidRawRight = 0;

// Счетчик фиксации резерва (<10% или <18мм)
int reserveCounterLeft = 0;
int reserveCounterRight = 0;
bool isReserveTriggered = false; // Глобальный флаг перманентного резерва

uint8_t packet[10]; // Гарантированный глобальный массив пакета (10 байт)

void drawCenterText(int y, const char* text) {
  int width = u8g2.getUTF8Width(text);
  u8g2.drawUTF8(((128 - width) / 2) + offset, y, text);
}

void drawFatSmile() {
  int cX = 64 + offset; int cY = 32;
  u8g2.drawCircle(cX, cY, 22);
  u8g2.drawDisc(cX - 10, cY - 8, 3); u8g2.drawDisc(cX + 10, cY - 8, 3);
  u8g2.drawVLine(cX, cY - 2, 6);
  u8g2.drawEllipse(cX, cY + 2, 12, 10, U8G2_DRAW_LOWER_LEFT | U8G2_DRAW_LOWER_RIGHT);
}

// === ЧЕСТНЫЙ РАСЧЕТ ОБЪЕМА СЕГМЕНТА БАЖ-35 ===
double calculateVolumeLiters(int h) {
  if (h <= 0) return 0.0;
  if (h > MAX_DIST) h = MAX_DIST; 
  
  double R = 119.0; double L = 890.0; 
  double area = R * R * acos((R - (double)h) / R) - (R - (double)h) * sqrt(2 * R * (double)h - (double)h * (double)h);
  double v_l = (area * L) / 1000000.0;

  if (v_l < 0.0) v_l = 0.0;
  return v_l; 
}

// === РОДНОЙ И ЕДИНСТВЕННО ВЕРНЫЙ ОПРОС ДЛЯ ESP32-C6 (115200 БОД) ===
int checkControlledChannel(int rxPin, int txPin) {
  Serial1.begin(115200, SERIAL_8N1, rxPin, txPin);
  while (Serial1.available() > 0) Serial1.read(); 
  
  Serial1.write(0x55); 
  delay(65); 
  
  int avail = Serial1.available();
  if (avail >= 10) {
    while (Serial1.available() > 0 && Serial1.peek() != 0xFF) {
      Serial1.read();
    }
    
    if (Serial1.available() >= 10) {
      for (int i = 0; i < 10; i++) {
        packet[i] = Serial1.read();
      }
      
      uint16_t sum = 0;
      for (int i = 0; i < 9; i++) sum += packet[i];
      
      if ((sum & 0xFF) == packet[9]) {
        int d = (packet[1] << 8) | packet[2];
        if (d > 0 && d <= MAX_DIST) return d;
      }
    }
  }
  return 0;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  Wire.begin(2, 22); 
  u8g2.begin(); u8g2.enableUTF8Print();
}
/**
 * @file sketch_uaz_gbo_v016.ino (Часть 2 из 4)
 * @brief Начало loop(), мульти-кнопка (4 экрана / Рестарт 3-5с / Сон 5+с) и блок Интро
 */

void loop() {
  unsigned long currentMillis = millis();

  // === ОБРАБОТКА МУЛЬТИ-КНОПКИ (GPIO3) ===
  bool btnReading = (digitalRead(BUTTON_PIN) == LOW);
  
  if (btnReading && !btnLastState) { 
    btnTimer = currentMillis; 
    btnLastState = true; 
    longPressTriggered = false; 
  } 
  else if (!btnReading && btnLastState) {
    unsigned long pDur = currentMillis - btnTimer; 
    btnLastState = false;
    
    if (!longPressTriggered) {
      // 1. Отпустили в окне от 3 до 5 секунд -> Выполняем СБРОС СИСТЕМЫ
      if (pDur >= 3000 && pDur < 5000) {
        u8g2.setPowerSave(0);
        u8g2.clearBuffer(); u8g2.drawFrame(offset, 0, 124, 64); 
        u8g2.setFont(u8g2_font_10x20_t_cyrillic);
        drawCenterText(28, "СБРОС"); drawCenterText(52, "СИСТЕМЫ..."); 
        u8g2.sendBuffer();
        delay(1500); 
        ESP.restart();
      }
      // 2. Короткий клик (50 мс - 2 сек): карусель из 4 экранов или пробуждение
      else if (pDur >= 50 && pDur < 2000) {
        if (screenPowerSave) {
          screenPowerSave = false;
          u8g2.setPowerSave(0);
        } else {
          displayMode++; 
          if (displayMode > 3) displayMode = 0; // 0:%, 1:L, 2:мм, 3:ЗП
        }
      }
    }
  }

  // Индикация и срабатывание при зажатой кнопке
  if (btnReading && !longPressTriggered) {
    unsigned long holdDuration = currentMillis - btnTimer;
    
    // В окне 3 - 5 секунд подсказываем: отпустишь сейчас — будет рестарт
    if (holdDuration >= 3000 && holdDuration < 5000) {
      if (!screenPowerSave) {
        u8g2.clearBuffer(); u8g2.drawFrame(offset, 0, 124, 64);
        u8g2.setFont(u8g2_font_10x20_t_cyrillic);
        drawCenterText(28, "РЕСТАРТ?"); drawCenterText(52, "ОТПУСТИ..."); 
        u8g2.sendBuffer();
      }
    }
    // Передержали дольше 5 секунд -> Переключаем СОН ЭКРАНА
    else if (holdDuration >= 5000) {
      longPressTriggered = true; // Блокируем рестарт при отпускании
      screenPowerSave = !screenPowerSave;
      
      if (screenPowerSave) {
        u8g2.clearBuffer(); u8g2.drawFrame(offset, 0, 124, 64);
        u8g2.setFont(u8g2_font_6x13_t_cyrillic); 
        drawCenterText(36, "ЭКРАН ВЫКЛ..."); 
        u8g2.sendBuffer();
        delay(800);
        u8g2.setPowerSave(1); // Полное гашение матрицы OLED
      } else {
        u8g2.setPowerSave(0); // Пробуждение матрицы OLED
        u8g2.clearBuffer(); u8g2.drawFrame(offset, 0, 124, 64);
        u8g2.setFont(u8g2_font_6x13_t_cyrillic); 
        drawCenterText(36, "ЭКРАН ВКЛ"); 
        u8g2.sendBuffer();
        delay(800);
      }
    }
  }

  // --- БЛОК СТАРТОВОГО ИНТРО С ПЕРВИЧНЫМ ЗАХВАТОМ ЯКОРЕЙ ---
  if (!introDone) {
    static int scr = 0; u8g2.clearBuffer(); u8g2.drawFrame(offset, 0, 124, 64);
    if (scr == 0) {
      drawFatSmile(); u8g2.sendBuffer();
      for (int i = 0; i < 5; i++) {
        int r = checkControlledChannel(SENSOR_1_RX, SENSOR_1_TX);
        if (r > 0) { 
          minBaselineLeft = r; distLeft = r; lastValidRawLeft = r; lastValidTime1 = currentMillis; initLeft = true; 
          if (r < 18) reserveCounterLeft = 10; // Если бак пуст со старта — сразу взводим резерв
          break; 
        }
        delay(40);
      }
      scr++; delay(2000);
    }
    else if (scr == 1) { 
      u8g2.setFont(u8g2_font_cu12_t_cyrillic); drawCenterText(28, "Привет,"); drawCenterText(48, "****!"); /* Впишите своё имя вместо звёздочек. Кавычки оставьте. */ u8g2.sendBuffer();
      for (int i = 0; i < 5; i++) {
        int r = checkControlledChannel(SENSOR_2_RX, SENSOR_2_TX);
        if (r > 0) { 
          minBaselineRight = r; distRight = r; lastValidRawRight = r; lastValidTime2 = currentMillis; initRight = true; 
          if (r < 18) reserveCounterRight = 10;
          break; 
        }
        delay(40);
      }
      scr++; delay(2000);
    } 
    else if (scr == 2) { 
      u8g2.setFont(u8g2_font_10x20_t_cyrillic); drawCenterText(28, "Only"); drawCenterText(50, "forward!"); 
      u8g2.setFont(u8g2_font_6x10_tf); 
      u8g2.setCursor(84 + offset, 12); // Сдвинули на 2 пикселя вправо (было 88)
      u8g2.print("v0.1.6"); 
      u8g2.sendBuffer();
      delay(2000); introDone = true; 
    }
  }
  // --- РАБОЧИЙ БОЕВОЙ ЦИКЛ (Крутится всегда, даже при выключенном экране) ---
  else {
    static unsigned long lastSwitch = 0; 
    static int activeChannel = 0; 
    
    if (currentMillis - lastSwitch > 400) {
      lastSwitch = currentMillis;
      activeChannel = (activeChannel == 0) ? 1 : 0;
    }

    // === ОПРОС ЛЕВОГО БАКА (ЭТАЛОННЫЙ MIN-BASELINE ИЗ v0.1.3) ===
    if (activeChannel == 0) {
      int res = checkControlledChannel(SENSOR_1_RX, SENSOR_1_TX);
      if (res > 0) {
        lastValidRawLeft = res;
        lastValidTime1 = currentMillis;

        if (!initLeft) { 
          minBaselineLeft = res; 
          distLeft = res;
          initLeft = true; 
        } else {
          if (res < 18) { reserveCounterLeft++; } // Считаем прострелы ниже 10% (18 мм)

          // --- ЛОГИКА ФИЛЬТРАЦИИ MIN-BASELINE (ЛЕВЫЙ) ---
          if (res < minBaselineLeft) {
            // Уровень упал ниже текущего минимума -> новый бетонный «пол»
            minBaselineLeft = res;
            distLeft = res;
          } else {
            // Шум или газировка вверх (+) -> жесткое табу выше +2% от якоря
            double maxAllowedLimit = minBaselineLeft * (1.0 + (MAX_GROWTH_PERCENT / 100.0));
            if ((double)res > maxAllowedLimit) {
              distLeft = (int)round(maxAllowedLimit); // Срезаем выше потолка
            } else {
              distLeft = res; // В пределах коридора +2% пропускаем
            }
          }
        }
      } else if (currentMillis - lastValidTime1 < HOLD_TIME_MS) {
        // Держим последний просчитанный distLeft 3.5 минуты при кипении
      } else {
        distLeft = 0; 
        initLeft = false; 
      }
    } 
    // === ОПРОС ПРАВОГО БАКА (ЭТАЛОННЫЙ MIN-BASELINE ИЗ v0.1.3) ===
    else {
      int res = checkControlledChannel(SENSOR_2_RX, SENSOR_2_TX);
      if (res > 0) {
        lastValidRawRight = res;
        lastValidTime2 = currentMillis;

        if (!initRight) { 
          minBaselineRight = res; 
          distRight = res;
          initRight = true; 
        } else {
          if (res < 18) { reserveCounterRight++; }

          // --- ЛОГИКА ФИЛЬТРАЦИИ MIN-BASELINE (ПРАВЫЙ) ---
          if (res < minBaselineRight) {
            minBaselineRight = res;
            distRight = res;
          } else {
            double maxAllowedLimit = minBaselineRight * (1.0 + (MAX_GROWTH_PERCENT / 100.0));
            if ((double)res > maxAllowedLimit) {
              distRight = (int)round(maxAllowedLimit);
            } else {
              distRight = res;
            }
          }
        }
      } else if (currentMillis - lastValidTime2 < HOLD_TIME_MS) {
        // Держим последний просчитанный distRight 3.5 минуты
      } else {
        distRight = 0;
        initRight = false;
      }
    }

    // === ФИНАЛЬНЫЙ ЯКОРЬ НА КОНЕЧНЫЙ РЕЗУЛЬТАТ И ТРИГГЕР РЕЗЕРВА ===
    bool s1Ok = (currentMillis - lastValidTime1 < HOLD_TIME_MS) && (distLeft > 0);
    bool s2Ok = (currentMillis - lastValidTime2 < HOLD_TIME_MS) && (distRight > 0);
    int rawHAvg = (s1Ok && s2Ok) ? (distLeft + distRight) / 2 : (s1Ok ? distLeft : distRight);
    int hAvg = 0;

    if (s1Ok || s2Ok) {
      if (!initTotal) {
        minBaselineTotal = rawHAvg;
        hAvg = rawHAvg;
        initTotal = true;
      } else {
        if (rawHAvg < minBaselineTotal) {
          minBaselineTotal = rawHAvg;
          hAvg = rawHAvg;
        } else {
          double maxTotalLimit = minBaselineTotal * (1.0 + (MAX_GROWTH_PERCENT / 100.0));
          if ((double)rawHAvg > maxTotalLimit) {
            hAvg = (int)round(maxTotalLimit); // Табу на скачок даже при отвале одного из баков
          } else {
            hAvg = rawHAvg;
          }
        }
      }
    } else {
      initTotal = false;
      hAvg = 0;
    }
    
    if (reserveCounterLeft >= 8 || reserveCounterRight >= 8 || ((s1Ok || s2Ok) && hAvg > 0 && hAvg < 18)) {
      isReserveTriggered = true; 
    }
    // === БЛОК ОТРИСОВКИ ГРАФИКИ (250 мс) ===
    static unsigned long lastUpdate = 0;
    bool isShowingRestartPrompt = btnReading && ((currentMillis - btnTimer) >= 3000) && ((currentMillis - btnTimer) < 5000);

    if (currentMillis - lastUpdate > 250 && !screenPowerSave && !isShowingRestartPrompt) {
      lastUpdate = currentMillis;
      static bool blinkState = false; blinkState = !blinkState;

      // Считаем спарку строго от защищённого финального якоря hAvg
      double totalLiters = (s1Ok || s2Ok) ? (calculateVolumeLiters(hAvg) * 2.0) : 0.0;
      finalMmDisplay = hAvg;

      if (totalLiters > 68.0) totalLiters = 68.0;
      finalLitersDisplay = (int)round(totalLiters);

      if (hAvg >= CALIBRATION_100_PERCENT) {
        totalPercent = 100;
      } else {
        totalPercent = (int)round(((double)hAvg / (double)CALIBRATION_100_PERCENT) * 100.0);
      }
      if (totalPercent < 0) totalPercent = 0;

      u8g2.clearBuffer(); 
      u8g2.drawFrame(offset, 0, 124, 64);
      char buf[16];

      // --- СПЕЦ-ЭКРАН №4: "ЗП" (ЗАПРАВКА / СТРОГИЙ МИНИМАЛИЗМ) ---
      // Перекрывает "РЕЗЕРВ", отключает прогресс-бар и маркеры L/R
      if (displayMode == 3) {
        u8g2.setFont(u8g2_font_6x13_t_cyrillic);
        u8g2.drawUTF8(96 + offset, 12, "ЗП");

        if (s1Ok || s2Ok) {
          int litersToFill = 68 - finalLitersDisplay;
          if (litersToFill < 0) litersToFill = 0;
          
          u8g2.setFont(u8g2_font_logisoso28_tf);
          sprintf(buf, "%d", litersToFill); 
          int w = u8g2.getUTF8Width(buf); 
          int x_pos = (128 - w - 15) / 2 + offset; 
          u8g2.drawUTF8(x_pos, 46, buf); 
          u8g2.setFont(u8g2_font_10x20_t_cyrillic); 
          u8g2.drawUTF8(x_pos + w + 2, 46, "L");
        } else {
          // Датчики на сухом дне (слепая зона) — выводим семейную пасхалку "MAX"
          u8g2.setFont(u8g2_font_logisoso28_tf);
          int w = u8g2.getUTF8Width("MAX");
          u8g2.drawUTF8(((128 - w) / 2) + offset, 46, "MAX");
        }
      }
      // --- ШТАТНЫЕ ЭКРАНЫ №1-3 (%, L, мм) ---
      else {
        // Верхний статус связи
        u8g2.setFont(u8g2_font_6x13_t_cyrillic);
        if (s1Ok && s2Ok) u8g2.drawUTF8(78 + offset, 12, "Ок");
        else if (s1Ok || s2Ok) u8g2.drawUTF8(76 + offset, 12, "1 БАК");
        else u8g2.drawUTF8(65 + offset, 12, "НЕТ СВЯЗИ");

        // ЦЕНТРАЛЬНАЯ ЗОНА: Негативный "РЕЗЕРВ" или штатные показатели
        if (isReserveTriggered) {
          u8g2.drawBox(10 + offset, 18, 104, 24);  // Белая плашка по центру
          u8g2.setDrawColor(0);                     // Черный текст (негатив)
          u8g2.setFont(u8g2_font_10x20_t_cyrillic);
          drawCenterText(37, "РЕЗЕРВ");
          u8g2.setDrawColor(1);                     // Возвращаем обычный цвет
        } else {
          u8g2.setFont(u8g2_font_logisoso28_tf);
          
          if (displayMode == 0) {
            sprintf(buf, "%d", totalPercent); int w = u8g2.getUTF8Width(buf); int x_pos = (128 - w - 15) / 2 + offset; 
            u8g2.drawUTF8(x_pos, 40, buf); u8g2.setFont(u8g2_font_10x20_t_cyrillic); u8g2.drawUTF8(x_pos + w + 2, 40, "%");
          } 
          else if (displayMode == 1) {
            sprintf(buf, "%d", finalLitersDisplay); int w = u8g2.getUTF8Width(buf); int x_pos = (128 - w - 15) / 2 + offset; 
            u8g2.drawUTF8(x_pos, 40, buf); u8g2.setFont(u8g2_font_10x20_t_cyrillic); u8g2.drawUTF8(x_pos + w + 2, 40, "L");
          } 
          else if (displayMode == 2) {
            sprintf(buf, "%d", finalMmDisplay); int w = u8g2.getUTF8Width(buf); int x_pos = (128 - w - 25) / 2 + offset; 
            u8g2.drawUTF8(x_pos, 40, buf); u8g2.setFont(u8g2_font_cu12_t_cyrillic); u8g2.drawUTF8(x_pos + w + 4, 36, "мм");
          }
        }

        // Индикаторы L / R и нижний прогресс-бар (только для экранов 0, 1, 2)
        u8g2.setFont(u8g2_font_6x10_tf);
        if (s1Ok) u8g2.drawUTF8(5 + offset, 44, "L"); else if (blinkState) u8g2.drawUTF8(5 + offset, 44, "!"); 
        if (s2Ok) u8g2.drawUTF8(118 + offset - 6, 44, "R"); else if (blinkState) u8g2.drawUTF8(118 + offset - 6, 44, "!"); 

        u8g2.drawFrame(14 + offset, 48, 100, 8);
        if (totalPercent > 0) u8g2.drawBox(14 + offset + 2, 50, (totalPercent * 96) / 100, 4);
      }

      u8g2.sendBuffer();
    }
  }
}
