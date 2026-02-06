// learning_mode.cpp
#include "learning_mode.h"
#include "batcheck.h"
#include <Preferences.h>
#include "esp_task_wdt.h"  // 看门狗

// 使用Preferences保存校准数据
Preferences preferences;
const char* CALIBRATION_NAMESPACE = "bat_calib";
const char* KEY_MAX_VOLTAGE = "max_volt";
const char* KEY_MIN_VOLTAGE = "min_volt";
const char* KEY_CALIB_DONE = "calib_done";

LearningMode learningMode;

LearningMode::LearningMode() {
    state = LEARN_IDLE;
    startTime = 0;
    progress = 0;
    maxVoltage = MAX_VOLTAGE;  // 默认使用最大值（4200mV = 4.2V）
    minVoltage = MIN_VOLTAGE;  // 默认使用最小值（2500mV = 2.5V）
    calibrationDone = false;
    ledState = false;
    lastLedToggle = 0;
    lastAutoCalibrationTime = 0;
    autoCalibrationInterval = 86400000UL;  // 默认24小时（1天），可通过setAutoCalibrationInterval修改
}

void LearningMode::begin() {
    loadCalibration();
    lastAutoCalibrationTime = millis();  // 初始化时记录当前时间，避免立即触发自动校准
    Serial.println("[LEARN] 学习模式模块初始化");
    Serial.printf("[LEARN] 自动校准间隔: %lu小时\n", (unsigned long)(autoCalibrationInterval / 3600000));
}

void LearningMode::update() {
    if (state == LEARN_IDLE) return;
    
    // 喂看门狗，防止校准过程中长时间阻塞导致重启
    esp_task_wdt_reset();
    
    unsigned long now = millis();
    
    // 防止startTime未初始化导致的问题
    if (startTime == 0) {
        startTime = now;
    }
    
    switch(state) {
        case LEARN_WAITING:
            // 等待30秒后自动取消
            {
                unsigned long elapsed = (now >= startTime) ? (now - startTime) : (ULONG_MAX - startTime + now + 1);
                if (elapsed > 30000) {
                    cancel();
                    Serial.println("[LEARN] 等待超时，自动取消");
                }
            }
            break;
            
        case LEARN_CALIBRATING:
            // 更新校准数据（添加超时保护）
            {
                unsigned long calibrateStart = millis();
                calibrateVoltage();
                unsigned long calibrateDuration = millis() - calibrateStart;
                if (calibrateDuration > 100) {
                    Serial.printf("[LEARN] 警告：calibrateVoltage执行时间过长: %lums\n", calibrateDuration);
                }
            }
            
            // 更新进度（假设校准需要60秒）
            {
                unsigned long elapsed = (now >= startTime) ? (now - startTime) : (ULONG_MAX - startTime + now + 1);
                if (elapsed > 0) {
                    progress = min(100, (int)(elapsed * 100 / 60000));
                }
                
                // 60秒后自动完成
                if (elapsed > 60000) {
                    complete();
                }
            }
            break;
            
        case LEARN_COMPLETE:
            // 完成状态持续3秒后返回空闲
            digitalWrite(LED_BUILTIN, HIGH);
            
            {
                unsigned long elapsed = (now >= startTime) ? (now - startTime) : (ULONG_MAX - startTime + now + 1);
                if (elapsed > 3000) {  // 3秒后
                    state = LEARN_IDLE;
                    digitalWrite(LED_BUILTIN, LOW);  // 明确关闭LED
                    Serial.println("[LEARN] 学习模式结束");
                }
            }
            break;
    }
    if (state != LEARN_COMPLETE && state != LEARN_IDLE) {
        updateLED();
    }
    lastUpdateTime = now;
}

void LearningMode::start() {
    if (state == LEARN_IDLE) {
        state = LEARN_CALIBRATING;  // 直接开始，不需要确认
        startTime = millis();
        // 重置电压记录，使用当前电压作为初始值
        float currentVolt = readBatteryVoltage();
        maxVoltage = currentVolt;
        minVoltage = currentVolt;
        Serial.println("[LEARN] 手动学习模式开始,请正常使用60秒");
        Serial.printf("[LEARN] 初始电压: %.0fmV\n", currentVolt);
    }
}

void LearningMode::startAuto() {
    // 自动校准：静默启动，不打印提示信息（或只打印到串口）
    if (state == LEARN_IDLE) {
        state = LEARN_CALIBRATING;
        startTime = millis();
        float currentVolt = readBatteryVoltage();
        maxVoltage = currentVolt;
        minVoltage = currentVolt;
        Serial.println("[LEARN] 自动校准开始（静默模式）");
        Serial.printf("[LEARN] 初始电压: %.0fmV\n", currentVolt);
    }
}

void LearningMode::setAutoCalibrationInterval(unsigned long intervalMs) {
    autoCalibrationInterval = intervalMs;
    Serial.printf("[LEARN] 自动校准间隔已设置为: %lu小时\n", (unsigned long)(intervalMs / 3600000));
}

void LearningMode::checkAndStartAutoCalibration() {
    // 只在空闲状态时才能启动自动校准
    // 添加额外检查，确保系统状态正常
    if (state == LEARN_IDLE) {
        // 快速检查电压是否正常（避免在低电压时启动自动校准）
        float v = readBatteryVoltage();
        if (v > 0 && v < 2500) {
            Serial.printf("[LEARN] 自动校准：电压过低(%.0fmV)，跳过本次校准\n", v);
            lastAutoCalibrationTime = millis();  // 更新时间戳，避免立即再次触发
            return;
        }
        
        startAuto();
        lastAutoCalibrationTime = millis();  // 更新自动校准时间戳
        Serial.printf("[LEARN] 自动校准已启动（间隔%lu小时）\n", (unsigned long)(autoCalibrationInterval / 3600000));
    }
}



void LearningMode::cancel() {
    state = LEARN_IDLE;
    digitalWrite(LED_BUILTIN, LOW);  // 明确关闭LED
    Serial.println("[LEARN] 学习模式已取消");
}

void LearningMode::complete() {
    state = LEARN_COMPLETE;
    startTime = millis();
    progress = 100;
    calibrationDone = true;
    
    saveCalibration();
    
    // 如果是自动校准完成的，更新自动校准时间戳
    lastAutoCalibrationTime = millis();
    
    Serial.println("[LEARN] 学习模式完成");
    Serial.printf("[LEARN] 记录电压范围: %.0fmV - %.0fmV\n", minVoltage, maxVoltage);
}

void LearningMode::calibrateVoltage() {
    // 喂看门狗，防止ADC读取阻塞
    esp_task_wdt_reset();
    
    float voltage = readBatteryVoltage();
    
    // 更新最大最小值（使用平滑更新，避免瞬时波动）
    if (voltage > maxVoltage) {
        maxVoltage = voltage;
    }
    if (voltage < minVoltage) {
        minVoltage = voltage;
    }
    
    // 每10秒打印一次进度
    static unsigned long lastPrint = 0;
    unsigned long now = millis();
    if (now - lastPrint > 10000 || lastPrint == 0) { // 每10秒打印一次
        lastPrint = now;
        Serial.printf("[LEARN] 校准中... 进度: %d%%, 当前电压: %.0fmV, 电压范围: %.0f-%.0fmV\n", 
                     progress, voltage, minVoltage, maxVoltage);
    }
    
    // 再次喂狗，确保不会超时
    esp_task_wdt_reset();
}

void LearningMode::updateLED() {
    if (!shouldShowLED()) return;
    
    unsigned long now = millis();
    unsigned long interval = 0;
    
    switch(state) {
        case LEARN_WAITING:
            interval = 500; // 慢闪
            break;
        case LEARN_CALIBRATING:
            interval = 200; // 快闪
            break;
        case LEARN_COMPLETE:
            interval = 1000; // 慢闪
            break;
        default:
            return;
    }
    
    if (now - lastLedToggle > interval) {
        lastLedToggle = now;
        ledState = !ledState;
        digitalWrite(LED_BUILTIN, ledState);
    }
}

bool LearningMode::shouldShowLED() const {
    return state != LEARN_IDLE;
}

void LearningMode::saveCalibration() {
    // 保存校准数据到Preferences（非易失性存储）
    preferences.begin(CALIBRATION_NAMESPACE, false); // false = 读写模式
    
    // 确保最小值小于最大值，且范围合理
    if (minVoltage > maxVoltage) {
        float temp = minVoltage;
        minVoltage = maxVoltage;
        maxVoltage = temp;
    }
    
    // 确保电压范围合理（最小不能太小，最大不能太大）
    if (minVoltage < 2500) minVoltage = 2500; // 防止异常低值
    if (maxVoltage > 4500) maxVoltage = 4500; // 防止异常高值
    if (maxVoltage - minVoltage < 500) {
        // 如果范围太小（小于500mV），使用默认值
        minVoltage = MIN_VOLTAGE;
        maxVoltage = MAX_VOLTAGE;
        Serial.println("[LEARN] 警告：电压范围太小，使用默认值");
    }
    
    preferences.putFloat(KEY_MAX_VOLTAGE, maxVoltage);
    preferences.putFloat(KEY_MIN_VOLTAGE, minVoltage);
    preferences.putBool(KEY_CALIB_DONE, true);
    
    preferences.end();
    
    Serial.printf("[LEARN] 校准数据已保存: %.0fmV - %.0fmV\n", minVoltage, maxVoltage);
}

void LearningMode::loadCalibration() {
    // 从Preferences加载校准数据
    preferences.begin(CALIBRATION_NAMESPACE, true); // true = 只读模式
    
    if (preferences.getBool(KEY_CALIB_DONE, false)) {
        maxVoltage = preferences.getFloat(KEY_MAX_VOLTAGE, MAX_VOLTAGE);
        minVoltage = preferences.getFloat(KEY_MIN_VOLTAGE, MIN_VOLTAGE);
        calibrationDone = true;
        
        // 验证加载的数据是否合理
        if (minVoltage >= maxVoltage || minVoltage < 2500 || maxVoltage > 4500) {
            // 数据不合理，使用默认值
            maxVoltage = MAX_VOLTAGE;
            minVoltage = MIN_VOLTAGE;
            calibrationDone = false;
            Serial.println("[LEARN] 加载的校准数据不合理，使用默认值");
        } else {
            Serial.printf("[LEARN] 校准数据已加载: %.0fmV - %.0fmV\n", minVoltage, maxVoltage);
        }
    } else {
        // 没有保存的校准数据，使用默认值
        maxVoltage = MAX_VOLTAGE;
        minVoltage = MIN_VOLTAGE;
        calibrationDone = false;
        Serial.println("[LEARN] 未找到校准数据，使用默认值");
    }
    
    preferences.end();
}