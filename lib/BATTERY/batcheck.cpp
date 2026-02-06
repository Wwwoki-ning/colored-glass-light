// batcheck.cpp
#include "batcheck.h"
#include "learning_mode.h"  // 需要包含此头文件以访问learningMode
#include "esp_sleep.h"
#include "esp_task_wdt.h"  // 看门狗
#include "driver/gpio.h"
#include "esp32-hal-gpio.h"

// 电池检测相关参数
#define MIN_VOLTAGE 2500 // 2.5V - 电池最低电压（用于电量计算）
#define LOW_VOLTAGE 3000 // 3.0V - 低电压保护阈值（低于此值停止工作）
#define LOW_VOLTAGE_RECOVER 3200 // 3.2V - 低电压保护恢复阈值（必须高于LOW_VOLTAGE，避免反复抖动）
#define DIM_VOLTAGE_1 3400 // 3.4V - 开始限亮阈值（降低功耗，减少掉压复位）
#define DIM_VOLTAGE_2 3200 // 3.2V - 更强限亮阈值
#define MAX_VOLTAGE 4200 // 4.2V - 电池最高电压（满电）
#define BATTERY_PIN 3 // 电池电压采集引脚
#define KEY2_WAKE_PIN 5       // 按键2引脚，用于休眠唤醒
#define LED_STRIP_POWER_PIN 6 // 灯带电源控制：高电平接通，低电平关断

// 全局变量
bool isSleeping = false;
unsigned long sleepStartTime = 0;
SystemState g_systemState=SYS_NORMAL;     // 正常工作状态
BatteryShowState g_batteryShowState = BATTERY_SHOW_IDLE;
static unsigned long g_batteryShowSubStateStartTime = 0;
int g_batteryShowPercent = 0; // 记录计算出的电量，避免重复计算（供其他模块使用）

// 低电压保护锁存：当触发过放保护后，避免“亮灯->掉压->复位->再亮灯”的死循环
static bool g_lowVoltageLock = false;

// 低电压提示（极低功耗：只点亮1~2颗LED，且亮度很低）
static void showLowBatteryHint() {
    // 尽量短、尽量少灯珠，避免进一步掉压
    uint8_t prev = FastLED.getBrightness();
    FastLED.setBrightness(5);
    FastLED.clear();
    borderLeds[0] = CRGB::Red;
    if (NUM_BORDER_LEDS > 1) borderLeds[1] = CRGB::Red;
    FastLED.show();
    delay(80);
    FastLED.clear();
    FastLED.show();
    delay(80);
    FastLED.setBrightness(prev);
}




// 配置ADC引脚和衰减
void setupBatteryADC() {
    analogReadResolution(12); // 设置12位分辨率 (0-4095)
    analogSetAttenuation(ADC_11db); // 设置11dB衰减，量程约0-3.1V
    pinMode(3, INPUT); // GPIO3 作为ADC输入
    Serial.println("电池ADC初始化完成。");
}

// ADC访问互斥标志（防止ADC并发访问）
static bool isReadingADC = false;
static unsigned long adcLockTime = 0; // 记录ADC锁定时间，用于超时检测
static float lastVoltage = 0; // 缓存上次读取的电压值

// 读取电池电压并返回实际电压值（单位：mV）
float readBatteryVoltage() {
    // 喂看门狗（防止ADC读取时死锁导致看门狗复位）
    esp_task_wdt_reset();
    
    // 防止并发访问ADC（如果正在读取，等待一小段时间）
    unsigned long waitStart = millis();
    unsigned long maxWait = 30; // 进一步减少等待时间到30ms，避免长时间阻塞
    
    // 检查是否有死锁（ADC被锁定超过100ms，更严格的检测）
    if (isReadingADC && adcLockTime > 0 && (millis() - adcLockTime > 100)) {
        Serial.println("[BAT] 严重警告：ADC死锁检测（超过100ms），强制释放！");
        isReadingADC = false; // 强制释放锁
        adcLockTime = 0;
    }
    
    // 如果锁被占用，最多等待30ms
    unsigned long waitCount = 0;
    while (isReadingADC && (millis() - waitStart < maxWait) && waitCount < 30) {
        delay(1); // 等待最多30ms
        waitCount++;
    }
    
    // 如果等待超时，返回缓存值（避免死锁）
    if (isReadingADC) {
        Serial.println("[BAT] 警告：ADC读取超时，返回缓存值");
        return (lastVoltage > 0) ? lastVoltage : 3700.0f; // 返回上次读取的值，如果为0则返回默认值3.7V
    }
    
    // 获取锁并记录时间
    isReadingADC = true;
    adcLockTime = millis();
    
    // 快速读取ADC，尽量减少锁定时间（添加异常保护）
    int adcValue = 0;
    unsigned long readStart = millis();
    adcValue = analogRead(BATTERY_PIN); // 读取 ADC 值，范围 0 到 4095
    
    // 检查读取是否异常（超过50ms认为异常）
    if (millis() - readStart > 50) {
        Serial.println("[BAT] 警告：ADC读取时间异常长");
    }
    
    // 立即释放锁
    isReadingADC = false;
    adcLockTime = 0;
    
    // 检查ADC值是否有效
    if (adcValue < 0 || adcValue > 4095) {
        Serial.println("[BAT] 警告：ADC值异常，使用缓存值");
        return (lastVoltage > 0) ? lastVoltage : 3700.0f;
    }
    
    // 计算电压
    float readVoltage = (adcValue / 4095.0) * 3.1; // 将 ADC 值转换为实际电压，参考电压为 3.1V
    float actualVoltage = readVoltage / 0.7308; // 考虑分压比 (3.1 / 4.2 = 0.7308)
    float voltage = actualVoltage * 1000; // 转换为 mV
    
    // 检查电压值是否合理（2.5V - 4.5V范围）
    if (voltage < 2500 || voltage > 4500) {
        Serial.printf("[BAT] 警告：电压值异常（%.0fmV），使用缓存值\n", voltage);
        return (lastVoltage > 0) ? lastVoltage : 3700.0f;
    }
    
    // 更新缓存值
    lastVoltage = voltage;
    
    return voltage;
}

int getBatteryPercentage() {
    float actualVoltage = readBatteryVoltage();
    
    // 优先使用学习模式校准的数据，如果没有则使用默认值
    float minVolt = MIN_VOLTAGE;
    float maxVolt = MAX_VOLTAGE;
    
    if (learningMode.getCalibratedMaxVoltage() > 0 && learningMode.isCalibrationDone()) {
        minVolt = learningMode.getCalibratedMinVoltage();
        maxVolt = learningMode.getCalibratedMaxVoltage();
    }
    
    // 计算电量百分比
    int percent = 0;
    if (maxVolt > minVolt) {
        percent = map(actualVoltage, minVolt, maxVolt, 0, 100);
    }
    percent = constrain(percent, 0, 100); // 确保在0-100之间
    
    return percent;
}


void showBatteryLevel() {
    unsigned long now = millis();
    static BatteryShowState lastState = BATTERY_SHOW_IDLE;
    static unsigned long blinkStartTime = 0;      // *** 新增：闪烁专用计时器
    static unsigned long barShowStartTime = 0;    // *** 新增：电量条显示专用计时器
    static unsigned long lastLoopTime = 0;       // 记录上次循环时间，用于检测死循环
    static unsigned long functionStartTime = 0;  // 记录函数开始时间
    
    // 函数执行超时检测（防止死循环）
    if (functionStartTime == 0) {
        functionStartTime = now;
    } else if (now - functionStartTime > 2000) {  // 如果函数执行超过2秒，强制退出
        Serial.println("[BAT] 严重警告：showBatteryLevel执行超时，强制退出！");
        g_batteryShowState = BATTERY_SHOW_FINISHED;  // 强制完成
        functionStartTime = 0;
        lastLoopTime = 0;
        return;
    }
    
    // 死循环检测：如果两次调用间隔超过10秒，可能是死循环
    if (lastLoopTime > 0 && (now - lastLoopTime > 10000)) {
        Serial.println("[BAT] 严重警告：检测到可能的死循环，重置状态！");
        g_batteryShowState = BATTERY_SHOW_IDLE;
        lastLoopTime = 0;
        functionStartTime = 0;
        return;
    }
    lastLoopTime = now;
    
    // 状态切换调试
    if (g_batteryShowState != lastState) {
        Serial.printf("[BAT] 状态切换: %d -> %d\n", lastState, g_batteryShowState);
        lastState = g_batteryShowState;
    }

    // === 状态1: 初始化 ===
    if (g_batteryShowState == BATTERY_SHOW_IDLE) {
        functionStartTime = now;  // 重置函数开始时间
        
        // 安全读取电量，添加超时保护
        unsigned long readStart = millis();
        g_batteryShowPercent = getBatteryPercentage();
        
        // 检查读取是否超时（超过200ms认为异常）
        if (millis() - readStart > 200) {
            Serial.println("[BAT] 警告：电量读取超时，使用默认值");
            g_batteryShowPercent = 50; // 使用默认值50%，避免死锁
        }
        
        // 确保电量值有效
        if (g_batteryShowPercent < 0 || g_batteryShowPercent > 100) {
            Serial.println("[BAT] 警告：电量值异常，使用默认值");
            g_batteryShowPercent = 50;
        }
        
        Serial.printf("[BAT] 初始电量: %d%%\n", g_batteryShowPercent);
        
        g_batteryShowState = BATTERY_SHOW_BLINK;
        blinkStartTime = now; // *** 为闪烁状态重置专用计时器
        return;
    }

    // === 状态2: 闪烁3次 ===
    if (g_batteryShowState == BATTERY_SHOW_BLINK) {
        unsigned long blinkElapsed = now - blinkStartTime; // *** 使用专用计时
        int blinkPhase = (blinkElapsed / 200) % 2;  // 每200ms切换相位 (0:亮, 1:灭)
        int blinkCount = blinkElapsed / 400;        // 每400ms完成一次亮灭循环
        
        // 低功耗闪烁：仅点亮少量灯珠，禁止“全灯白亮”
        CRGB blinkColor;
        if (g_batteryShowPercent < 20) blinkColor = CRGB::Red;
        else if (g_batteryShowPercent < 60) blinkColor = CRGB::Yellow;
        else blinkColor = CRGB::Green;

        FastLED.clear();
        if (blinkPhase == 0 && blinkCount < 3) {
            // 只点亮头尾2颗，保证可见同时尽量省电
            borderLeds[0] = blinkColor;
            borderLeds[NUM_BORDER_LEDS - 1] = blinkColor;
        }
        FastLED.show();
        
        // 检查是否已完成3次闪烁
        if (blinkCount >= 3) {
            Serial.println("[BAT] 闪烁结束，进入电量条显示");
            g_batteryShowState = BATTERY_SHOW_BAR;
            barShowStartTime = now; // *** 为电量条状态重置专用计时器
            FastLED.clear();
            FastLED.show();
        }
        return;
    }

    // === 状态3: 显示电量条 ===
    if (g_batteryShowState == BATTERY_SHOW_BAR) {
        unsigned long barElapsed = now - barShowStartTime; // *** 使用电量条专用计时
        
        // 每秒更新一次显示（使用缓存值，避免频繁读取ADC）
        static unsigned long lastBarUpdate = 0;
        if (now - lastBarUpdate >= 1000) {
            lastBarUpdate = now;
            
            // 绘制电量条
            FastLED.clear();
            // 计算需要点亮的灯珠数量
            // 使用浮点数计算，然后四舍五入，使显示更准确
            float ledsFloat = (g_batteryShowPercent / 100.0) * NUM_BORDER_LEDS;
            int ledsToLight = (int)(ledsFloat + 0.5); // 四舍五入
            ledsToLight = constrain(ledsToLight, 0, NUM_BORDER_LEDS);
            
            // 根据电量百分比显示不同颜色
            CRGB color;
            if (g_batteryShowPercent < 20) {
                color = CRGB::Red;      // 低电量：红色
            } else if (g_batteryShowPercent < 60) {
                color = CRGB::Yellow;   // 中等电量：黄色
            } else {
                color = CRGB::Green;    // 高电量：绿色
            }
            
            // 点亮对应数量的灯珠
            for (int i = 0; i < ledsToLight; i++) {
                borderLeds[i] = color;
            }
            
            FastLED.show();
            // 移除readBatteryVoltage()调用，避免ADC冲突，使用缓存值
            Serial.printf("[BAT] 电量条: %d%% (%d/%d灯珠), 已显示%lu秒\n", 
                         g_batteryShowPercent, ledsToLight, NUM_BORDER_LEDS, barElapsed/1000);
        }
        
        // 检查电量条是否已显示满5秒
        if (barElapsed >= 5000) { // *** 现在这5秒是纯电量条显示时间
            Serial.println("[BAT] 5秒电量条显示结束");
            g_batteryShowState = BATTERY_SHOW_FINISHED;
            FastLED.clear();
            FastLED.show();
        }
        return;
    }

    // === 状态4: 完成 ===
    if (g_batteryShowState == BATTERY_SHOW_FINISHED) {
        // 等待主状态机切换（减少延时，避免阻塞）
        functionStartTime = 0;  // 重置函数开始时间
        delay(1);
        return;
    }
    
    // 异常状态保护：如果状态不在预期范围内，重置
    if (g_batteryShowState < BATTERY_SHOW_IDLE || g_batteryShowState > BATTERY_SHOW_FINISHED) {
        Serial.println("[BAT] 严重错误：电量显示状态异常，强制重置！");
        g_batteryShowState = BATTERY_SHOW_IDLE;
        lastLoopTime = 0;
        functionStartTime = 0;
    }
}

//读取电池电量百分比并返回
void handleBattery() {
    // 读取电池电压
    float actualVoltage = readBatteryVoltage();

    // 1) 低电压保护（加“连续判定”，避免瞬时掉压抖动）
    static uint8_t lowCount = 0;
    if (actualVoltage > 0 && actualVoltage < LOW_VOLTAGE) {
        if (lowCount < 10) lowCount++;
    } else {
        lowCount = 0;
    }

    if (lowCount >= 3) { // 连续3次低电压才触发保护（避免动画瞬时电流导致误判）
        if (!g_lowVoltageLock) {
            Serial.printf("[BAT] 电池电压过低(%.0fmV)，进入保护锁存...\n", actualVoltage);
        }
        g_lowVoltageLock = true;
        g_systemState = SYS_OFF;
    }

    // 2) 电压恢复到阈值以上，解除锁存（避免一直无法唤醒）
    if (g_lowVoltageLock && actualVoltage >= LOW_VOLTAGE_RECOVER) {
        Serial.printf("[BAT] 电池电压恢复(%.0fmV)，解除保护锁存\n", actualVoltage);
        g_lowVoltageLock = false;
    }

    // 注：不再对正常动画进行亮度限制，保持最佳表现效果
    // 低电压保护仅通过进入休眠模式来实现，不影响显示效果
}

// 初始化灯带电源控制引脚（GPIO6，默认关断）
void initLedStripPower() {
    pinMode(LED_STRIP_POWER_PIN, OUTPUT);
    digitalWrite(LED_STRIP_POWER_PIN, LOW);
}

// 灯带电源通断：true=接通，false=关断
void setLedStripPower(bool on) {
    digitalWrite(LED_STRIP_POWER_PIN, on ? HIGH : LOW);
}

// 进入休眠模式
void enterSleepMode() {
    Serial.println("准备进入低功耗休眠模式...");
    setLedStripPower(false); // 关断灯带电源（GPIO6 低电平）

    // 若当前处于低电压保护，禁止做“渐变熄灯”（渐变过程也会反复show，可能进一步掉压）
    // 直接快速关灯，尽量减少瞬时电流与掉压复位。
    float vBeforeSleep = readBatteryVoltage();
    bool lowProtectNow = g_lowVoltageLock || (vBeforeSleep > 0 && vBeforeSleep < LOW_VOLTAGE);

    if (!lowProtectNow) {
        // 1) 非低电压：平滑降低LED亮度，减少PMOS切换噪声
        uint8_t currentBrightness = FastLED.getBrightness();
        for (int i = currentBrightness; i >= 0; i -= 10) {
            FastLED.setBrightness((uint8_t)max(i, 0));
            FastLED.show();
            delay(30);
        }
        FastLED.setBrightness(0);
        FastLED.show();
        delay(50);
    } else {
        // 低电压：快速关灯
        FastLED.setBrightness(0);
        FastLED.clear();
        FastLED.show();
        delay(10);
    }

    // 2) 关闭LED数据 + 置数据线低电平
    FastLED.clear();
    FastLED.show();
    delay(30);
    pinMode(2, OUTPUT); // BORDER_PIN = 2
    digitalWrite(2, LOW);
    delay(lowProtectNow ? 80 : 300);
    
    // 4. 关闭ADC以节省功耗（电池检测在休眠时不需要）
    // ESP32-C3的ADC在休眠时会自动关闭，但明确关闭更安全
    
    // 4.1. 降低CPU频率以节省功耗（在进入休眠前）
    // 降低CPU频率可以减少动态功耗
    // ESP32 Arduino框架使用setCpuFrequencyMhz函数
    setCpuFrequencyMhz(80); // 降低到80MHz（ESP32-C3支持的最低频率之一，可以降低功耗约30-40%）
    
    // 4.2. 禁用WiFi和蓝牙（如果启用）以节省功耗
    // 虽然代码中蓝牙已经注释掉，但为了安全还是检查并关闭
    // 注意：这些操作在Arduino框架中可能不需要，因为WiFi/蓝牙未启用时不会消耗功耗
    // 但明确关闭可以确保没有后台进程运行
    
    // 5. 确保按键2已释放，避免进入休眠后立即唤醒（按键2在 GPIO5）
    unsigned long waitStart = millis();
    while (digitalRead(KEY2_WAKE_PIN) == LOW && (millis() - waitStart < 500)) {
        delay(10);
    }
    
    // 6. 配置按键2（GPIO 5）作为唤醒源
    gpio_wakeup_enable((gpio_num_t)KEY2_WAKE_PIN, GPIO_INTR_LOW_LEVEL); // 低电平触发唤醒
    esp_sleep_enable_gpio_wakeup(); // 启用GPIO唤醒功能
    
    // 7. 标记休眠状态
    isSleeping = true;
    sleepStartTime = millis();
    
    Serial.println("进入轻量级休眠模式（长按按键2可唤醒）...");
    Serial.flush();
    delay(50);

    // 关闭串口以节省功耗
    Serial.end();

    delay(lowProtectNow ? 50 : 200);

    // 8) 进入休眠；若电压仍低于恢复阈值，则唤醒后直接回到休眠，避免“唤醒->亮灯->掉压复位”的循环
    while (true) {
        esp_light_sleep_start();

        // 唤醒后执行到这里：重新初始化串口（因为之前关闭了）
        Serial.begin(115200);
        delay(30);

        Serial.println("系统已唤醒！");
        isSleeping = false;

        // 恢复CPU频率到正常值
        setCpuFrequencyMhz(160);

        // 读取一次电压：低于恢复阈值时，不允许进入正常工作（避免继续掉压/复位）
        float vAfterWake = readBatteryVoltage();
        if (vAfterWake > 0 && vAfterWake < LOW_VOLTAGE_RECOVER) {
            Serial.printf("[BAT] 唤醒后电压仍低(%.0fmV)，拒绝开机，继续休眠\n", vAfterWake);
            showLowBatteryHint();

            // 再次快速关灯并回到休眠
            FastLED.setBrightness(0);
            FastLED.clear();
            FastLED.show();
            pinMode(2, OUTPUT);
            digitalWrite(2, LOW);

            // 等待按键释放，避免立即再次唤醒（按键2在 GPIO5）
            unsigned long ws = millis();
            while (digitalRead(KEY2_WAKE_PIN) == LOW && (millis() - ws < 800)) {
                delay(10);
            }

            isSleeping = true;
            Serial.flush();
            Serial.end();
            delay(50);
            continue; // 继续进入light sleep
        }

        // 电压已恢复，允许退出休眠
        break;
    }
    
    // 8. 检查唤醒原因
    esp_sleep_wakeup_cause_t wakeup_reason = esp_sleep_get_wakeup_cause();
    if (wakeup_reason == ESP_SLEEP_WAKEUP_GPIO) {
        Serial.println("唤醒原因：按键2（GPIO 5）");
        uint64_t gpio_mask = esp_sleep_get_gpio_wakeup_status();
        if (gpio_mask & (1ULL << KEY2_WAKE_PIN)) {
            Serial.println("确认：GPIO 5 触发了唤醒");
        }
    } else {
        Serial.printf("唤醒原因：其他（%d）\n", wakeup_reason);
    }
    
    // 9. 禁用GPIO唤醒功能，避免与正常按键中断冲突
    gpio_wakeup_disable((gpio_num_t)KEY2_WAKE_PIN);
    
    // 10. 重新初始化按键2的GPIO和中断（关键步骤）
    // 休眠后GPIO配置可能被改变，导致按键无法工作
    // 调用key模块提供的重新初始化函数
    buttonReinitPin2();
    
    // 11. 重新初始化LED引脚和FastLED
    pinMode(2, OUTPUT);
    // 恢复FastLED亮度设置
    FastLED.setBrightness(FastLED.getBrightness() == 0 ? 80 : FastLED.getBrightness()); // 低电压保护可能把亮度压到很低
    
    Serial.println("按键和LED已重新初始化");
}

// 唤醒系统
void wakeUp() {
    isSleeping = false;
    setLedStripPower(true); // 接通灯带电源（GPIO6 高电平）
    Serial.println("系统唤醒");
}

// 辅助函数：显示电量条
void displayBatteryBar(int percent) {
    FastLED.clear();
    int ledsToLight = map(percent, 0, 100, 0, NUM_BORDER_LEDS);
    ledsToLight = constrain(ledsToLight, 0, NUM_BORDER_LEDS);
    
    for (int i = 0; i < ledsToLight; i++) {
        if (percent < 20) borderLeds[i] = CRGB::Red;
        else if (percent < 60) borderLeds[i] = CRGB::Yellow;
        else borderLeds[i] = CRGB::Green;
    }
}

// 辅助函数：计算电量百分比（示例）
int calculateBatteryPercent() {
    float voltage = readBatteryVoltage(); // 你的读取函数
    return map(constrain(voltage, MIN_VOLTAGE, MAX_VOLTAGE), 
               MIN_VOLTAGE, MAX_VOLTAGE, 0, 100);
}