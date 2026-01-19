#include "border.h"

// ====== 海浪流动渐变效果测试 ======

#define BORDER_PIN 2

CRGB borderLeds[NUM_BORDER_LEDS];




// 两组颜色定义（RGB格式）
// 第一组：蓝色系
CRGB blueColors[3] = {
  CRGB(23, 45, 157),    // 深蓝
  CRGB(1, 169, 242),    // 蓝
  CRGB(0, 226, 224)     // 浅蓝
};

// 第二组：暖色系
CRGB warmColors[3] = {
  CRGB(255, 157, 82),   // 橘
  CRGB(208, 222, 2),    // 橘黄
  CRGB(254, 215, 0)     // 黄
};

// 初始化函数
void setupBorder() {
  FastLED.addLeds<WS2812B, BORDER_PIN, GRB>(borderLeds, NUM_BORDER_LEDS);
  FastLED.setBrightness(80);
    Serial.println("边框灯带初始化完成。");
}




//  优化的平滑海浪冷色系（修复可能的突变问题）
void testOptimizedBlueWave() {
  static float time = 0.0f;
  static float breathPhase = 0.0f;
  
  // 更新时间
  time += 0.01f;
  breathPhase += 0.005f;
  
  if (time > 100.0f) time = 0.0f;
  if (breathPhase > TWO_PI) breathPhase = 0.0f;
  
  // 使用连续的颜色渐变函数
  for (int i = 0; i < NUM_BORDER_LEDS; i++) {
    // 计算位置参数（确保连续）
    float pos = (float)i / NUM_BORDER_LEDS + time * 0.1f;
    
    // 使用三个正弦波叠加创造更自然的变化
    float wave1 = sin(pos * TWO_PI * 1.0f + time);
    float wave2 = sin(pos * TWO_PI * 2.0f + time * 1.3f) * 0.5f;
    float wave3 = sin(pos * TWO_PI * 0.5f + time * 0.7f) * 0.3f;
    
    float combined = (wave1 + wave2 + wave3) / 1.8f;  // 归一化到大约-1到1
    
    // 映射到0-1范围
    float normalized = (combined + 1.0f) / 2.0f;
    
    // 蓝色系RGB渐变参数（基于三角函数）
    uint8_t r = 50  + sin(normalized * TWO_PI)        * 40;
    uint8_t g = 130 + sin(normalized * TWO_PI + 1.0f) * 125;
    uint8_t b = 190 + cos(normalized * TWO_PI + 2.0f) * 65;
    
    // 应用呼吸效果
    float breath = (sin(breathPhase + i * 0.2f) + 1.0f) / 2.0f;
    breath = breath * 0.3f + 0.7f;  // 0.7-1.0
    
    CRGB color(r * breath, g * breath, b * breath);
    borderLeds[i] = color;
  }
  
  FastLED.show();
  delay(40);
}

// 前置声明
CRGB getThemeColor(uint8_t hueInput);

// 自定义颜色波浪函数（用于THEME_CUSTOM主题）
void testCustomColorWave() {
  static float time = 0.0f;
  static float breathPhase = 0.0f;
  
  // 更新时间
  time += 0.01f;
  breathPhase += 0.005f;
  
  if (time > 100.0f) time = 0.0f;
  if (breathPhase > TWO_PI) breathPhase = 0.0f;
  
  // 使用连续的颜色渐变函数
  for (int i = 0; i < NUM_BORDER_LEDS; i++) {
    // 计算位置参数（确保连续）
    float pos = (float)i / NUM_BORDER_LEDS + time * 0.1f;
    
    // 使用三个正弦波叠加创造更自然的变化
    float wave1 = sin(pos * TWO_PI * 1.0f + time);
    float wave2 = sin(pos * TWO_PI * 2.0f + time * 1.3f) * 0.5f;
    float wave3 = sin(pos * TWO_PI * 0.5f + time * 0.7f) * 0.3f;
    
    float combined = (wave1 + wave2 + wave3) / 1.8f;  // 归一化到大约-1到1
    float normalized = (combined + 1.0f) / 2.0f;      // 映射到0-1范围
    
    // 使用getThemeColor函数获取颜色（会根据自定义颜色生成）
    uint8_t hueInput = (uint8_t)(normalized * 255);
    CRGB baseColor = getThemeColor(hueInput);
    
    // 应用呼吸效果
    float breath = (sin(breathPhase + i * 0.2f) + 1.0f) / 2.0f;
    breath = breath * 0.3f + 0.7f;  // 0.7-1.0
    
    borderLeds[i] = baseColor;
    borderLeds[i].nscale8((uint8_t)(255 * breath)); // 应用呼吸亮度
  }
  
  FastLED.show();
  delay(40);
}

//暖色系波浪函数
void testWarmOptimizedWave() {
  static float time = 0.0f;
  static float breathPhase = 0.0f;
  
  // 更新时间
  time += 0.01f;
  breathPhase += 0.005f;
  
  if (time > 100.0f) time = 0.0f;
  if (breathPhase > TWO_PI) breathPhase = 0.0f;
  
  // 使用连续的颜色渐变函数
  for (int i = 0; i < NUM_BORDER_LEDS; i++) {
    // 计算位置参数（确保连续）
    float pos = (float)i / NUM_BORDER_LEDS + time * 0.1f;
    
    // 使用三个正弦波叠加创造更自然的变化
    float wave1 = sin(pos * TWO_PI * 1.0f + time);
    float wave2 = sin(pos * TWO_PI * 2.0f + time * 1.3f) * 0.5f;
    float wave3 = sin(pos * TWO_PI * 0.5f + time * 0.7f) * 0.3f;
    
    float combined = (wave1 + wave2 + wave3) / 1.8f;  // 归一化到大约-1到1
    
    // 映射到0-1范围
    float normalized = (combined + 1.0f) / 2.0f;
    
    // 暖色系RGB渐变参数（基于三角函数）
    // 从深橙(255,100,0)到亮黄(255,255,150)再到粉橙(255,180,100)
    uint8_t r = 200 + sin(normalized * TWO_PI) * 55;       // 红色部分：200-255
    uint8_t g = 100 + sin(normalized * TWO_PI + 1.0f) * 100; // 绿色部分：100-200
    uint8_t b = 30 + cos(normalized * TWO_PI + 2.0f) * 50;  // 蓝色部分：30-80
    
    // 应用呼吸效果
    float breath = (sin(breathPhase + i * 0.2f) + 1.0f) / 2.0f;
    breath = breath * 0.3f + 0.7f;  // 0.7-1.0
    
    CRGB color(r * breath, g * breath, b * breath);
    borderLeds[i] = color;
  }
  
  FastLED.show();
  delay(40);
}

 PatternMode g_currentPattern =  PATTERN_WAVE;  // 初始动画模式
 ColorTheme g_currentTheme =  THEME_COOL;       // 初始颜色主题
 bool g_stateChanged = true;                  // 状态变化标志，用于重置效果

// 自定义颜色（HSV格式，用于THEME_CUSTOM主题）
static uint8_t g_customHue = 160;      // 色相 0-255
static uint8_t g_customSaturation = 255; // 饱和度 0-255
static uint8_t g_customValue = 255;      // 明度 0-255

// ====== 新版：基于主题区间的颜色获取函数 ======
// 返回值会严格限制在对应主题的色相范围内
CRGB getThemeColor(uint8_t hueInput) {
    // hueInput: 一个0-255的输入值，用于产生变化，通常来自时间或位置
    CHSV hsvColor;
    hsvColor.saturation = 240; // 可以略低于255，让颜色更柔和
    hsvColor.value = 255;
    
    // 定义每个主题的核心色相和允许的变化范围
    const uint8_t BASE_COOL = 160;  // 蓝色基色
    const uint8_t BASE_WARM = 20;   // 橙色/暖色基色 (不用0的红色，避免刺眼)
    const uint8_t THEME_HUE_RANGE = 40; // 允许在基色上下波动的范围
    
    uint8_t targetHue;
    
    switch(g_currentTheme) {
        case THEME_COOL:
            // 将输入映射到冷色区间 [BASE_COOL - RANGE, BASE_COOL + RANGE]
            targetHue = BASE_COOL + map(hueInput, 0, 255, -THEME_HUE_RANGE, THEME_HUE_RANGE);
            // 确保色相值在0-255内循环（处理边界）
            targetHue = (targetHue + 256) % 256;
            // 可选：可以进一步将色相“夹紧”在典型的冷色区域（如120-220）
            // targetHue = constrain(targetHue, 120, 220);
            break;
            
        case THEME_WARM:
            // 将输入映射到暖色区间 [BASE_WARM - RANGE, BASE_WARM + RANGE]
            targetHue = BASE_WARM + map(hueInput, 0, 255, -THEME_HUE_RANGE, THEME_HUE_RANGE);
            targetHue = (targetHue + 256) % 256;
            break;
            
        case THEME_CUSTOM:
            // 自定义颜色：基于用户选择的颜色，允许小幅变化
            targetHue = g_customHue + map(hueInput, 0, 255, -20, 20); // 在自定义颜色周围±20度变化
            targetHue = (targetHue + 256) % 256;
            hsvColor.saturation = g_customSaturation; // 使用自定义饱和度
            hsvColor.value = g_customValue; // 使用自定义明度
            hsvColor.hue = targetHue;
            {
                CRGB rgbColor; // 在作用域内声明变量
                hsv2rgb_rainbow(hsvColor, rgbColor);
                return rgbColor;
            }
            
        default:
            targetHue = 0;
    }
    
    hsvColor.hue = targetHue;
    
    CRGB rgbColor;
    hsv2rgb_rainbow(hsvColor, rgbColor);
    return rgbColor;
}
//旋转彩虹特效专属采色函数
CRGB getColorByTheme(uint8_t hueOffset = 0) {
    CHSV hsvColor;
    hsvColor.saturation = 255;
    hsvColor.value = 255;

    switch(g_currentTheme) {
        case THEME_COOL:
            hsvColor.hue = 160 + hueOffset; // 冷色基点为蓝色 (HUE=160)
            break;
        case THEME_WARM:
            hsvColor.hue = 0 + hueOffset;   // 暖色基点为红色 (HUE=0)
            break;
        case THEME_CUSTOM:
            hsvColor.hue = g_customHue + hueOffset; // 使用自定义色相
            hsvColor.saturation = g_customSaturation;
            hsvColor.value = g_customValue;
            {
                CRGB rgbColor; // 在作用域内声明变量
                hsv2rgb_rainbow(hsvColor, rgbColor);
                return rgbColor;
            }
        default:
            hsvColor.hue = 0;
    }
    CRGB rgbColor;
    hsv2rgb_rainbow(hsvColor, rgbColor);
    return rgbColor;
}

// ====== 优化后的中心扫描函数 (彩色渐变版) ======
void patternCenterScan() {
    static int16_t scanPos = 0;
    static int8_t scanDir = 1;
    static uint8_t hueOffset = 0; // 用于颜色渐变的全局偏移

    EVERY_N_MILLISECONDS(50) { // 控制扫描速度
        // 1. 淡出拖尾，创造运动感
        fadeToBlackBy(borderLeds, NUM_BORDER_LEDS, 50);

        // 2. 计算左右扫描点位置
        int left = (NUM_BORDER_LEDS / 2) + scanPos;
        int right = (NUM_BORDER_LEDS / 2) - scanPos;

        // 3. 关键：为当前扫描点计算动态颜色
        //    颜色基于扫描位置和全局偏移变化，形成渐变
        uint8_t hueForThisScan = hueOffset + (scanPos * 3); // “3”控制颜色变化速率

        if (left >= 0 && left < NUM_BORDER_LEDS) {
            borderLeds[left] = getThemeColor(hueForThisScan);
        }
        if (right >= 0 && right < NUM_BORDER_LEDS) {
            borderLeds[right] = getThemeColor(hueForThisScan);
        }

        FastLED.show();

        // 4. 更新扫描位置
        scanPos += scanDir;
        if (scanPos > NUM_BORDER_LEDS / 2 || scanPos < 0) {
            scanDir = -scanDir;
            scanPos += scanDir; // 防止卡在端点
        }
    }

    // 5. 缓慢地全局改变色相偏移，让整个色彩背景“流动”起来
    EVERY_N_MILLISECONDS(30) {
        hueOffset++;
    }
}
////////////////////////////////////////////////////////////////////
//追逐灯光
////////////////////////////////////////////////////////////////////
void patternColorChase() {
    static uint16_t chaseIndex = 0;
    static uint8_t hueOffset = 0;

    EVERY_N_MILLISECONDS(60) { // 控制追逐速度
        // 1. 所有灯珠快速淡出，形成清晰拖尾
        fadeToBlackBy(borderLeds, NUM_BORDER_LEDS, 60);

        // 2. 关键：为“头部”灯珠设置动态渐变颜色
        //    颜色基于追逐索引变化，形成循环彩虹效果
        uint8_t hueForThisLED = hueOffset + (chaseIndex * 5); // “5”控制拖尾颜色跨度

        // 设置头部和临近的几个灯珠，形成光晕（可选）
        borderLeds[chaseIndex % NUM_BORDER_LEDS] = getThemeColor(hueForThisLED);
        borderLeds[(chaseIndex + 1) % NUM_BORDER_LEDS] = getThemeColor(hueForThisLED + 20); // 稍浅
        borderLeds[(chaseIndex - 1 + NUM_BORDER_LEDS) % NUM_BORDER_LEDS] = getThemeColor(hueForThisLED + 10); // 稍浅

        FastLED.show();

        // 3. 移动头部索引
        chaseIndex++;
        if (chaseIndex >= NUM_BORDER_LEDS * 20) { // 循环若干次后归零，避免变量溢出
            chaseIndex = 0;
        }
    }

    // 4. 可选：让整个追逐色带缓慢平移
    EVERY_N_MILLISECONDS(40) {
        hueOffset += 2;
    }
}
////////////////////////////////////////////////////////////////////
//星光实现函数
////////////////////////////////////////////////////////////////////
void patternRandomTwinkle() {
    // 1. 定义参数：可调整这些值来改变效果
    #define TWINKLE_SPEED      50   // 星光更新速度（毫秒），值越小闪烁越快
    #define FADE_SPEED         80   // 淡出速度（0-255），值越大星星消失越快
    #define NEW_STAR_PROB     150   // 每帧产生新星的概率（0-255），值越大新星越多
    #define MAX_BRIGHTNESS    230   // 星星的最大亮度
    
    static uint8_t starLife[NUM_BORDER_LEDS] = {0}; // 每个灯珠的“寿命”值，0=熄灭
    
    EVERY_N_MILLISECONDS(TWINKLE_SPEED) {
        // 2. 让所有已亮的星星稍微变暗（寿命减少）
        for (int i = 0; i < NUM_BORDER_LEDS; i++) {
            if (starLife[i] > 0) {
                starLife[i]--; // 寿命衰减
                // 根据剩余寿命计算亮度（越年轻越亮）
                uint8_t brightness = map(starLife[i], 0, 255, 0, MAX_BRIGHTNESS);
                // 关键：为每颗星计算动态颜色偏移（基于其初始位置和当前寿命）
                uint8_t colorShift = (i * 10) + (millis() >> 4); // 综合空间和时间的偏移
                CRGB starColor = getThemeColor(colorShift);
                starColor.nscale8(brightness); // 应用亮度
                borderLeds[i] = starColor;
            } else {
                borderLeds[i] = CRGB::Black; // 寿命为0则熄灭
            }
        }
        
        // 3. 随机点亮新的“星星”
        if (random8() < NEW_STAR_PROB) { // 概率触发
            int pos = random16(NUM_BORDER_LEDS); // 随机位置
            if (starLife[pos] == 0) { // 确保该位置当前是暗的
                starLife[pos] = random8(200, 255); // 赋予一个随机初始寿命（较长的寿命）
            }
        }
        
        FastLED.show();
    }
}
// ====== 色彩梯度函数 (流动渐变版) ======
void patternColorGradient() {
    // 1. 定义参数：可调整这些值来改变效果
    #define GRADIENT_SPEED     30   // 渐变流动速度（毫秒），值越小流动越快
    #define GRADIENT_WIDTH    NUM_BORDER_LEDS // 渐变色带的波长（灯珠数）
    
    static uint16_t gradientOffset = 0; // 渐变的整体偏移量，用于实现流动
    
    EVERY_N_MILLISECONDS(GRADIENT_SPEED) {
        // 2. 为每个灯珠计算其在渐变带上的位置（0-255）
        for (int i = 0; i < NUM_BORDER_LEDS; i++) {
            // 将灯珠位置映射到色相环上的一个位置，加上偏移量实现流动
            uint8_t huePosition = (i * 256 / GRADIENT_WIDTH) + (gradientOffset % 256);
            
            // 关键：基于主题计算颜色，并加入动态偏移
            // 这里使用huePosition两次：一次决定主题内偏移，一次作为额外变化
            uint8_t themeHueOffset = huePosition; 
            CRGB baseColor = getColorByTheme(themeHueOffset);
            
            // 可选：添加一些亮度波动，让渐变更有质感
            uint8_t wave = sin8(i * 10 + gradientOffset); // 简单的正弦波
            uint8_t brightness = 150 + (wave / 4); // 亮度在150-200之间波动
            baseColor.nscale8(brightness);
            
            borderLeds[i] = baseColor;
        }
        
        FastLED.show();
        gradientOffset += 2; // 控制流动速度
    }
}


////////////////////////////////////////////
//灯光切换函数
////////////////////////////////////////////////



// 2. 模式执行函数（根据当前状态执行对应动作）
void executePattern() {
    // 如果状态改变，先清空屏幕（可选）
    if (g_stateChanged) {
        FastLED.clear();
        FastLED.show();
        g_stateChanged = false;
    }

    // 根据当前动画模式，调用对应的效果函数
    switch(g_currentPattern) {

        case PATTERN_WAVE:
            // 波浪模式：根据不同主题调用不同函数
            if(g_currentTheme==THEME_COOL)
                testOptimizedBlueWave();
            else if(g_currentTheme==THEME_WARM)
                testWarmOptimizedWave();
            else if(g_currentTheme==THEME_CUSTOM) {
                // 自定义颜色模式：使用HSV颜色生成波浪效果
                testCustomColorWave();
            }
            break;
        case PATTERN_SCAN:
            patternCenterScan();
            break;
        case PATTERN_CHASE:
            patternColorChase();
            break;
        case PATTERN_TWINKLE:
           patternRandomTwinkle();
            break;
        case PATTERN_GRADIENT:
            patternColorGradient();
            break;
    }
}


void switchPattern() {
    g_currentPattern = (PatternMode)((g_currentPattern + 1) % PATTERN_MAX);
    g_stateChanged = true;
    Serial.print("长按：模式切换为 ");
    Serial.println(g_currentPattern);
}

void switchTheme() {
    g_currentTheme = (ColorTheme)((g_currentTheme + 1) % THEME_MAX);
    g_stateChanged = true; // 主题切换也需要重置效果，让颜色立即生效
    Serial.print("短按：主题切换为 ");
    Serial.println(g_currentTheme);
}

// 设置自定义颜色（供蓝牙模块调用）
void setCustomColor(uint8_t hue, uint8_t saturation, uint8_t value) {
    g_customHue = hue;
    g_customSaturation = saturation;
    g_customValue = value;
    g_currentTheme = THEME_CUSTOM; // 自动切换到自定义主题
    g_stateChanged = true;
    Serial.printf("设置自定义颜色 HSV: %d, %d, %d\n", hue, saturation, value);
}
