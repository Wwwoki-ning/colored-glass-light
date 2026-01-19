#ifndef _BORDER_H_
#define _BORDER_H_
#include "fastled.h"

#define NUM_BORDER_LEDS 17
extern CRGB borderLeds[];
#define NUM_BORDER_LEDS 17

enum PatternMode {
    // PATTERN_OFF = 0,
    PATTERN_WAVE,      // 波浪
    PATTERN_SCAN,      // 中心扫描
    PATTERN_CHASE,     // 色彩追逐
    PATTERN_TWINKLE,   // 随机星光
    PATTERN_GRADIENT,  // 色彩梯度
    PATTERN_MAX        // 用于循环
};
enum ColorTheme {
    THEME_COOL = 0,    // 冷色主题
    THEME_WARM,        // 暖色主题
    THEME_CUSTOM,      // 自定义颜色主题（通过蓝牙设置）
    THEME_MAX
};


extern CRGB blueColors[3];
extern CRGB warmColors[3];


extern PatternMode g_currentPattern ; // 初始动画模式
extern ColorTheme g_currentTheme ;      // 初始颜色主题
extern bool g_stateChanged ;                  // 状态变化标志，用于重置效果


CHSV hsvConvert(int hue, int sat, int val);
void setupBorder();
void testOptimizedBlueWave();
void testWarmOptimizedWave();//主要功能函数暖色
void testCustomColorWave(); // 自定义颜色波浪函数


void patternColorChase();
void patternCenterScan();
void patternRandomTwinkle();
void patternColorGradient();
void switchPattern();
void executePattern();
void switchTheme();
int calculateBatteryPercent();
void displayBatteryBar(int percent);

// 自定义颜色设置函数（供蓝牙模块调用）
void setCustomColor(uint8_t hue, uint8_t saturation, uint8_t value);


#endif
