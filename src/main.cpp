// main.cpp
#include <Arduino.h>
#include "esp_sleep.h"
#include "esp_task_wdt.h"  // 看门狗
#include <esp_system.h>  // 复位原因（esp_reset_reason函数在此头文件）
#include "border.h"
#include  "key.h"
#include "ble.h"
#include "batcheck.h"
#include "learning_mode.h"

// ====== 上电低压安全启动（避免无开关时反复棕断重启）======
// 说明：3.3V附近电池内阻 + 上电瞬时负载（LED默认亮度 + BLE）容易让电压瞬间跌破棕断阈值，
//      导致“启动->掉压复位->再启动”的死循环。这里在setup早期先测压，再决定是否启动BLE/动画。
static constexpr float BOOT_SAFE_VOLTAGE_MV = 3100.0f;      // 低于此值进入安全启动（不启BLE/低亮度/可直接休眠）
static constexpr float BOOT_ALLOW_WORK_MV  = 3000.0f;      // 低于此值直接进入休眠（更保守，避免继续掉压）
static constexpr uint8_t BOOT_SAFE_BRIGHTNESS = 8;         // 安全启动亮度（尽量低）

// RTC保留：统计连续异常复位次数，用于“自救”进入安全模式
RTC_DATA_ATTR static uint8_t s_abnormalBootCount = 0;

static float readBatteryVoltageStable(uint8_t samples = 5) {
    float sum = 0;
    uint8_t ok = 0;
    for (uint8_t i = 0; i < samples; i++) {
        float v = readBatteryVoltage();
        if (v > 0) {
            sum += v;
            ok++;
        }
        delay(5);
        esp_task_wdt_reset();
    }
    if (ok == 0) return 0;
    return sum / ok;
}

// 发送状态更新到手机（当硬件按键改变状态时）
void sendStateUpdateToPhone() {
    // 只有在蓝牙连接时才发送
    if (!isBluetoothConnectedCheck()) {
        return;
    }
    // 延迟一点确保状态已经更新
    delay(50);
    int batteryPercent = getBatteryPercentage();
    float voltage = readBatteryVoltage();
    char response[128];
    snprintf(response, sizeof(response), 
        "STATUS:P:%d:T:%d:BAT:%d:V:%.0f", 
        g_currentPattern, g_currentTheme, batteryPercent, voltage);
    sendStatusToPhone(response);
    Serial.printf("[MAIN] 按键状态改变，已通知小程序: P=%d T=%d\n", g_currentPattern, g_currentTheme);
}

void setup() 
{
Serial.begin(115200);
delay(500);

// 配置看门狗（超时时间3秒）
esp_task_wdt_init(3, true);  // 3秒超时，启用panic处理
esp_task_wdt_add(NULL);      // 将当前任务添加到看门狗

Serial.println("[SETUP] 看门狗已启用（3秒超时）");

// 检查是否是异常复位（看门狗复位）
esp_reset_reason_t resetReason = esp_reset_reason();
if (resetReason == ESP_RST_WDT || resetReason == ESP_RST_PANIC || resetReason == ESP_RST_BROWNOUT) {
    Serial.println("[SETUP] 警告：检测到异常复位！");
    Serial.printf("[SETUP] 复位原因: %d\n", resetReason);
    if (s_abnormalBootCount < 10) s_abnormalBootCount++;
    // 如果是因为看门狗或崩溃复位，强制重置一些关键状态
    delay(1000);  // 等待1秒让用户看到消息
} else {
    // 正常复位：逐步降低计数
    if (s_abnormalBootCount > 0) s_abnormalBootCount--;
}

// 先初始化电池ADC，尽早判断是否允许启动高负载模块
setupBatteryADC();//电池检测初始化

// 初始化按键（保证后续能进入休眠/唤醒）
buttonInit();//按键初始化
initLedStripPower(); // 灯带电源控制（GPIO6，默认关断）

// 初始化灯带，但立即压低亮度，避免上电瞬时大电流
setupBorder();//灯带初始化
FastLED.setBrightness(BOOT_SAFE_BRIGHTNESS);
FastLED.clear();
FastLED.show();

// 上电早期测电压（多次采样取平均，减少瞬时抖动误判）
float vBoot = readBatteryVoltageStable(6);
Serial.printf("[SETUP] 上电电压: %.0fmV, abnormalBootCount=%u\n", vBoot, s_abnormalBootCount);

// “连续异常复位”或“电压偏低”时，进入安全启动：不启BLE、不跑高亮动画
bool forceSafeBoot = (s_abnormalBootCount >= 3);
bool lowBoot = (vBoot > 0 && vBoot < BOOT_SAFE_VOLTAGE_MV);

if (forceSafeBoot || lowBoot) {
    Serial.println("[SETUP] 进入安全启动：限制负载，避免棕断重启");
    setCpuFrequencyMhz(80);

    // 电压太低：直接进入休眠锁存（无需等待loop里再判定）
    if (vBoot > 0 && vBoot < BOOT_ALLOW_WORK_MV) {
        Serial.println("[SETUP] 电压过低，直接进入休眠保护");
        g_systemState = SYS_OFF;
        enterSleepMode(); // 进入休眠后，唤醒才会继续往下执行
    }
} else {
    // 电压正常：恢复默认亮度（border.cpp里默认80）
    FastLED.setBrightness(80);
}

// 仅正常状态下接通灯带电源（GPIO6）；SYS_OFF 或安全启动时保持关断，由唤醒或用户操作后再接通
if (g_systemState == SYS_NORMAL) {
    setLedStripPower(true);
}

// 只有在非安全启动时才启动BLE（BLE广播/连接也会带来瞬时电流）
// 省电策略：默认不启动BLE、不广播；需要用户“按键1双击”才开启可连接窗口
// 注：安全启动/低电压时同样不启动BLE，避免掉压复位
Serial.println("[SETUP] 默认关闭蓝牙广播：按键1双击后开启连接窗口");
 g_currentPattern = PATTERN_WAVE; // 初始动画模式
 g_currentTheme = THEME_COOL;      // 初始颜色主题
learningMode.begin(); // 学习模式初始化

Serial.println("[SETUP] 系统初始化完成");
}

void loop() {
    // 喂看门狗（必须在循环开始处）
    esp_task_wdt_reset();

    // 0. 蓝牙按需窗口维护（超时自动关闭BLE）
    bluetoothUpdate();
    
    // 1. 处理蓝牙命令（可能阻塞，喂狗）
    handleBluetoothCommand();
    esp_task_wdt_reset();  // 蓝牙处理后再喂一次
    
    // 2. 更新按键
     ButtonEvent btnEvent = buttonUpdate();
     // unsigned long g_batteryShowStartTime=millis(); // (无用局部变量，保留注释防误解)
     
    // 更新学习模式状态（内部已喂狗）
    learningMode.update();
    
    // 学习模式LED反馈
    learningMode.updateLED();
    esp_task_wdt_reset();  // 更新后喂狗
    
    // 自动校准检查：仅在普通模式下进行自动校准
    // 添加多重保护，防止异常状态导致死循环
    static unsigned long lastAutoCheckTime = 0;
    unsigned long now = millis();
    
    // 限制自动校准检查频率（每5秒最多检查一次），避免频繁检查
    if (g_systemState == SYS_NORMAL && 
        !learningMode.isActive() && 
        (now - lastAutoCheckTime >= 5000 || lastAutoCheckTime == 0)) {
        
        lastAutoCheckTime = now;
        
        // 使用安全的溢出保护时间比较
        unsigned long lastCalibTime = learningMode.getLastAutoCalibrationTime();
        unsigned long interval = learningMode.getAutoCalibrationInterval();
        
        // 防止millis()溢出导致的问题：如果时间差超过间隔的一半，认为已到时间
        unsigned long timeDiff;
        if (now >= lastCalibTime) {
            timeDiff = now - lastCalibTime;
        } else {
            // 处理millis()溢出的情况（虽然不太可能，但保险起见）
            timeDiff = (ULONG_MAX - lastCalibTime) + now + 1;
        }
        
        if (timeDiff >= interval) {
            learningMode.checkAndStartAutoCalibration();
        }
    }

     switch(g_systemState) 
     {
        case SYS_OFF:////////////////////////////////////////////////////////
            // 关闭状态，进入低功耗休眠
            // 注意：enterSleepMode()会真正进入休眠，唤醒后才会继续执行
            // 省电：进入休眠前确保BLE已关闭（避免后台广播/连接耗电）
            bluetoothStop();
            enterSleepMode();
            
            // 唤醒后，检查是否是按键2唤醒
            // 如果是按键2唤醒（ESP_SLEEP_WAKEUP_EXT0），切换到正常模式
            // 等待一小段时间让系统稳定
            delay(100);
            
            // 检查唤醒原因，如果是按键2唤醒，切换到正常模式
            // 同时检查按键2是否已释放（避免误触发）
            if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO) {
                // 等待按键释放，确保是长按唤醒而不是误触发（按键2在 GPIO5）
                unsigned long waitStart = millis();
                while (digitalRead(5) == LOW && (millis() - waitStart < 2000)) {
                    delay(10);
                }
                
                // 如果按键已释放，切换到正常模式
                if (digitalRead(5) == HIGH) {
                    wakeUp();
                    g_systemState = SYS_NORMAL; // 切换到正常模式
                    Serial.println("系统开启");
                }
            }
            // 如果不是按键唤醒，保持休眠状态（会再次进入休眠）
            break;
                       
        case SYS_NORMAL:////////////////////////////////////////////////////
        
        // === 优先处理学习模式取消 ===
        // 在正常模式下，双击按键2可以取消学习模式（电压校准期间也可取消）
        if (btnEvent == EV_DOUBLE_CLICK2) {
            if (learningMode.isActive()) {
                learningMode.cancel();
                Serial.println("[MAIN] 正常模式下双击按键2，已取消学习模式");
            }
            // 无论是否在学习模式，都继续处理其他逻辑
        }
        
        // 电压校准期间允许使用所有功能（换主题/模式、BLE、电量显示、关机等），仅不允许再次启动校准
        // 2. 根据按键1事件改变状态
        if (btnEvent == EV_DOUBLE_CLICK1)
        {
            // 按键1双击：开启小程序连接窗口（默认60秒），到期自动关闭BLE省电
            Serial.println("[MAIN] 按键1双击：开启蓝牙连接窗口");
            bluetoothStartPairingWindow(60000);
        }
        else if (btnEvent == EV_CLICK)
         {
            switchTheme(); // 短按换主题（颜色）
            // 状态改变后通知小程序
            sendStateUpdateToPhone();
        } 
        else if (btnEvent == EV_LONG_PRESS)
         {
            switchPattern(); // 长按换模式（动画）
            // 状态改变后通知小程序
            sendStateUpdateToPhone();
        }

        //3.按键2事件改变状态   
        else if (btnEvent == EV_CLICK2)
       {
        Serial.println("显示电池电量");
        g_systemState = SYS_SHOW_BATTERY; // 显示电池电量   
        g_batteryShowState = BATTERY_SHOW_IDLE; // 重置电量显示状态
        // 发送电量信息到小程序
        if (isBluetoothConnectedCheck()) {
            delay(50);
            int batteryPercent = getBatteryPercentage();
            float voltage = readBatteryVoltage();
            char response[64];
            snprintf(response, sizeof(response), "BATTERY:%d:%.0f", batteryPercent, voltage);
            sendStatusToPhone("OK:SHOW_BATTERY");
            delay(30);
            sendStatusToPhone(response);
            Serial.printf("[MAIN] 已发送电量信息到小程序: %d%%, %.0fmV\n", batteryPercent, voltage);
        }
        }
        else if (btnEvent == EV_LONG_PRESS2) {
        Serial.println("系统关闭");
        g_systemState = SYS_OFF; // 长按关机       
        // 状态改变后通知小程序
        if (isBluetoothConnectedCheck()) {
            sendStatusToPhone("OK:SLEEP");
        }
     }  
        
        
        executePattern();
        esp_task_wdt_reset();  // 动画执行后喂狗
        handleBattery();//电池保护
        esp_task_wdt_reset();  // 电池保护后喂狗
        break;

       case SYS_SHOW_BATTERY://///////////////////////////////////////
{
    // 更简洁的状态管理
    static unsigned long enterTime = 0;
    static unsigned long lastShowTime = 0; // 记录上次showBatteryLevel调用时间
    
    // 在电量显示模式下也要喂看门狗，防止长时间阻塞
    esp_task_wdt_reset();

    // 在电量显示模式下，双击按键2进入电量校准学习
    if (btnEvent == EV_DOUBLE_CLICK2) {
        Serial.println("[MAIN] 电量显示模式下双击按键2，进入电量校准学习");
        
        // 清理电量显示
        FastLED.clear();
        FastLED.show();
        
        // 重置电量显示状态
        g_batteryShowState = BATTERY_SHOW_IDLE;
        enterTime = 0;
        lastShowTime = 0;
        
        // 启动学习模式
        if (!learningMode.isActive()) {
            learningMode.start();
            Serial.println("[MAIN] 学习模式已启动，请正常使用60秒");
        } else {
            learningMode.cancel();
            Serial.println("[MAIN] 学习模式已取消");
        }
        
        // 返回正常模式（学习模式会在正常模式下运行）
        g_systemState = SYS_NORMAL;
        break; // 跳出，不执行下面的电量显示逻辑
    }
    
    // 记录进入时间
    if (enterTime == 0) {
        enterTime = millis();
        lastShowTime = millis();
        Serial.println("[MAIN] 进入电量显示模式");
        Serial.println("[MAIN] 提示：双击按键2可进入电量校准学习");
        // 如果学习模式已完成，使用校准数据
        if (learningMode.getCalibratedMaxVoltage() > 0) {
         Serial.println("[MAIN] 使用学习模式校准数据");
        }
        
        // 确保电量显示从初始状态开始
        if (g_batteryShowState != BATTERY_SHOW_IDLE) {
            Serial.println("[MAIN] 重置电量显示状态");
            g_batteryShowState = BATTERY_SHOW_IDLE;
        }
    }
    
    
    
    // 执行电量显示（添加超时保护）
    unsigned long showStart = millis();
    showBatteryLevel();
    unsigned long showDuration = millis() - showStart;
    
    // 如果showBatteryLevel执行时间超过100ms，记录警告
    if (showDuration > 100) {
        Serial.printf("[MAIN] 警告：showBatteryLevel执行时间过长: %lums\n", showDuration);
    }
    
    lastShowTime = millis();
    
    // 检查是否完成
    if (g_batteryShowState == BATTERY_SHOW_FINISHED) {
        Serial.println("[MAIN] 电量显示完成");
        
        // 短暂显示完成状态
        delay(300);
        
        // 清理显示
        FastLED.clear();
        FastLED.show();
        
        // 返回正常模式前，发送最终电量信息（添加超时保护）
        if (isBluetoothConnectedCheck()) {
            // 使用缓存值，避免再次读取ADC
            int batteryPercent = g_batteryShowPercent;
            // 快速读取电压（如果失败使用缓存值）
            float voltage = readBatteryVoltage();
            if (voltage <= 0) {
                // 如果读取失败，使用估算值（基于电量百分比）
                voltage = MIN_VOLTAGE + (batteryPercent / 100.0) * (MAX_VOLTAGE - MIN_VOLTAGE);
            }
            
            char response[64];
            snprintf(response, sizeof(response), "BATTERY:%d:%.0f", batteryPercent, voltage);
            sendStatusToPhone(response);
            delay(20); // 减少延时
            // 发送完整状态更新
            sendStateUpdateToPhone();
            Serial.printf("[MAIN] 电量显示完成，已发送最终电量: %d%%, %.0fmV\n", batteryPercent, voltage);
        }
        
        // 返回正常模式
        g_systemState = SYS_NORMAL;
        enterTime = 0; // 重置进入时间
        Serial.println("[MAIN] 返回正常模式");
    }
    // 超时保护（8秒）
    else if (millis() - enterTime > 8000) {
        Serial.println("[MAIN] 电量显示超时");
        
        // 清理
        FastLED.clear();
        FastLED.show();
        
        // 强制重置
        g_systemState = SYS_NORMAL;
        g_batteryShowState = BATTERY_SHOW_IDLE;
        enterTime = 0;
        
        Serial.println("[MAIN] 已强制返回正常模式");
    }
    break;
}
    }
    delay(10); 
}

