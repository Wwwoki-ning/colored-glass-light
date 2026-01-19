#include "key.h"

// 原有硬件配置保持不变
#define BUTTON_PIN1       10
#define BUTTON_PIN2       6
#define LONG_PRESS_MS     2000
#define DEBOUNCE_MS       50
#define DOUBLE_CLICK_MS   300  // 双击最大间隔时间

// 原有中断标志保持不变
static volatile bool g_buttonPressed1 = false;
static volatile bool g_buttonPressed2 = false;
static unsigned long g_pressStartTime1 = 0;
static unsigned long g_pressStartTime2 = 0;
static ButtonEvent g_lastEvent = EV_NONE;



static ButtonState btn1 = {0, 0, false, false};
static ButtonState btn2 = {0, 0, false, false};

// 双击检测专用变量 - 简化设计
static unsigned long lastReleaseTime1 = 0;
static unsigned long lastReleaseTime2 = 0;
static int clickCount1 = 0;
static int clickCount2 = 0;

// 中断服务函数保持不变
IRAM_ATTR void buttonISR1() {
    g_buttonPressed1 = true;
}

IRAM_ATTR void buttonISR2() {
    g_buttonPressed2 = true;
}

// 初始化函数保持不变
void buttonInit() {
    pinMode(BUTTON_PIN1, INPUT_PULLUP);
    pinMode(BUTTON_PIN2, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(BUTTON_PIN1), buttonISR1, CHANGE);
    attachInterrupt(digitalPinToInterrupt(BUTTON_PIN2), buttonISR2, CHANGE);
    Serial.println("按键模块初始化完成。");
}

// 重新初始化按键2（用于休眠唤醒后恢复）
void buttonReinitPin2() {
    // 先断开中断，避免冲突
    detachInterrupt(digitalPinToInterrupt(BUTTON_PIN2));
    delay(10); // 短暂延时确保中断断开
    // 重新配置GPIO和中断
    pinMode(BUTTON_PIN2, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(BUTTON_PIN2), buttonISR2, CHANGE);
    Serial.println("按键2已重新初始化。");
}

// 处理单个按键的状态机 - 简化版
ButtonEvent processButton(int buttonPin, ButtonState *btn, int buttonNum) {
    unsigned long now = millis();
    bool isPressed = (digitalRead(buttonPin) == LOW);
    ButtonEvent event = EV_NONE;
    
    // 处理按键按下
    if (isPressed && !btn->wasPressed) {
        btn->pressTime = now;
        btn->state = 1; // 进入按下状态
    }
    
    // 处理按键释放
    if (!isPressed && btn->wasPressed) {
        unsigned long pressDuration = now - btn->pressTime;
        
        // 消抖检查
        if (pressDuration > DEBOUNCE_MS) {
            // 短按（单击）处理
            if (pressDuration < LONG_PRESS_MS) {
                // 记录释放时间用于双击检测
                if (buttonNum == 1) {
                    lastReleaseTime1 = now;
                    clickCount1++;
                } else {
                    lastReleaseTime2 = now;
                    clickCount2++;
                }
                
                // 先不返回事件，等待可能的第二次点击
                btn->clickHandled = false;
            }
        }
        
        btn->state = 0; // 回到空闲状态
    }
    
    // 处理长按
    if (isPressed && btn->state == 1 && (now - btn->pressTime >= LONG_PRESS_MS)) {
        if (buttonNum == 1) {
            event = EV_LONG_PRESS;
        } else {
            event = EV_LONG_PRESS2;
        }
        btn->state = 2; // 长按已触发状态
    }
    
    // 处理长按后的释放
    if (!isPressed && btn->state == 2) {
        btn->state = 0;
    }
    
    btn->wasPressed = isPressed;
    return event;
}

// 双击检测函数 - 在主循环中独立调用
ButtonEvent checkDoubleClick(int buttonNum) {
    unsigned long now = millis();
    ButtonEvent event = EV_NONE;
    
    if (buttonNum == 1) {
        // 检查双击超时
        if (clickCount1 > 0 && (now - lastReleaseTime1 > DOUBLE_CLICK_MS)) {
            if (clickCount1 == 1) {
                // 超时，是单击
                event = EV_CLICK;
            } else if (clickCount1 >= 2) {
                // 双击
                event = EV_DOUBLE_CLICK1;
            }
            clickCount1 = 0; // 重置计数
        }
    } else if (buttonNum == 2) {
        if (clickCount2 > 0 && (now - lastReleaseTime2 > DOUBLE_CLICK_MS)) {
            if (clickCount2 == 1) {
                event = EV_CLICK2;
            } else if (clickCount2 >= 2) {
                event = EV_DOUBLE_CLICK2;
            }
            clickCount2 = 0;
        }
    }
    
    return event;
}

// 主更新函数 - 重构为更简洁的逻辑
ButtonEvent buttonUpdate() {
    unsigned long now = millis();
    ButtonEvent currentEvent = EV_NONE;
    
    // 处理中断标志
    bool pressed1 = g_buttonPressed1;
    bool pressed2 = g_buttonPressed2;
    g_buttonPressed1 = false;
    g_buttonPressed2 = false;
    
    // 处理按键1的单击和长按
    ButtonEvent btn1Event = processButton(BUTTON_PIN1, &btn1, 1);
    if (btn1Event != EV_NONE) {
        currentEvent = btn1Event;
    }
    
    // 处理按键2的单击和长按
    ButtonEvent btn2Event = processButton(BUTTON_PIN2, &btn2, 2);
    if (btn2Event != EV_NONE) {
        currentEvent = btn2Event;
    }
    
    // 独立检测双击（优先级高于单击）
    ButtonEvent doubleEvent1 = checkDoubleClick(1);
    if (doubleEvent1 != EV_NONE) {
        currentEvent = doubleEvent1;
        // 如果是双击，清除单击计数
        if (doubleEvent1 == EV_DOUBLE_CLICK1) {
            clickCount1 = 0;
        }
    }
    
    ButtonEvent doubleEvent2 = checkDoubleClick(2);
    if (doubleEvent2 != EV_NONE) {
        currentEvent = doubleEvent2;
        if (doubleEvent2 == EV_DOUBLE_CLICK2) {
            clickCount2 = 0;
        }
    }
    
    g_lastEvent = currentEvent;
    return currentEvent;
}