// batcheck.h
#ifndef BATTERY_H
#define BATTERY_H

#include "border.h"
#include "key.h"

// 电池检测相关参数（需要在头文件中定义，以便其他模块使用）
#define MIN_VOLTAGE 2500 // 2.5V - 电池最低电压（用于电量计算）
#define MAX_VOLTAGE 4200 // 4.2V - 电池最高电压（满电）




/// @brief /////////////////////////
// 系统状态枚举
//////////////////////////////////////////////////////////////////////


enum SystemState {
    SYS_OFF ,    // 关闭状态
    SYS_NORMAL,     // 正常工作状态
    SYS_SHOW_BATTERY   // 临时显示电量

};
// 在全局或静态变量区，为电量显示定义子状态
enum BatteryShowState {
    BATTERY_SHOW_IDLE = 0,    // 空闲（未显示）
    BATTERY_SHOW_BLINK,       // 正在闪烁
    BATTERY_SHOW_BAR,         // 正在显示电量条
    BATTERY_SHOW_FINISHED     // 显示完成（可返回主模式）
};

// 2. 系统状态机
extern SystemState g_systemState ;     // 正常工作状态
extern BatteryShowState g_batteryShowState;


extern bool isSleeping; // 休眠状态标志
extern int g_batteryShowPercent; // 电量显示时的电量百分比（供其他模块使用）

void setupBatteryADC();
int getBatteryPercentage();
void handleBattery(); // 处理电池电量
float readBatteryVoltage();
void showBatteryLevel();
void handleBattery();
void enterSleepMode(); // 进入休眠模式
void wakeUp(); // 唤醒系统
void initLedStripPower();   // 初始化灯带电源控制引脚（GPIO6）
void setLedStripPower(bool on); // 灯带电源通断：true=接通，false=关断

#endif
// batcheck.h

