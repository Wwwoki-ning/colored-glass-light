// learning_mode.h - 全新的学习模式模块
#ifndef LEARNING_MODE_H
#define LEARNING_MODE_H

#include <Arduino.h>

// 学习模式状态
enum LearningModeState {
    LEARN_IDLE,           // 空闲状态
    LEARN_WAITING,        // 等待开始（需要确认）
    LEARN_CALIBRATING,    // 校准中
    LEARN_COMPLETE        // 学习完成
};

class LearningMode {
private:
    LearningModeState state;
    unsigned long startTime;
    unsigned long lastUpdateTime;
    int progress;
    
    // 电压记录
    float maxVoltage;
    float minVoltage;
    bool calibrationDone;
    
    // LED反馈状态
    bool ledState;
    unsigned long lastLedToggle;
    
    // 自动校准相关
    unsigned long lastAutoCalibrationTime;  // 上次自动校准时间
    unsigned long autoCalibrationInterval;  // 自动校准间隔（毫秒），默认24小时，可修改
    
public:
    LearningMode();
    
    void begin();
    void update();  // 在主循环中调用
    
    // 状态控制
    void start();           // 开始学习模式（手动）
    void startAuto();       // 开始自动校准（静默启动）
    void cancel();          // 取消学习
    void complete();        // 完成学习
    
    // 自动校准配置
    void setAutoCalibrationInterval(unsigned long intervalMs);  // 设置自动校准间隔（毫秒）
    unsigned long getAutoCalibrationInterval() const { return autoCalibrationInterval; }
    unsigned long getLastAutoCalibrationTime() const { return lastAutoCalibrationTime; }
    void checkAndStartAutoCalibration();  // 检查并启动自动校准（更新lastAutoCalibrationTime）
    
    // 状态查询
    bool isActive() const { return state != LEARN_IDLE; }
    bool isWaiting() const { return state == LEARN_WAITING; }
    int getProgress() const { return progress; }
    LearningModeState getState() const { return state; }
    
    // LED反馈
    void updateLED();  // 更新LED指示
    bool shouldShowLED() const;  // 是否需要显示LED
    
    // 校准数据
    float getCalibratedMaxVoltage() const { return maxVoltage; }
    float getCalibratedMinVoltage() const { return minVoltage; }
    bool isCalibrationDone() const { return calibrationDone; }
    
private:
    void calibrateVoltage();
    void saveCalibration();
    void loadCalibration();
    void updateProgress();
};

extern LearningMode learningMode;

#endif