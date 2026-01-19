

#ifndef _KEY_H_
#define _KEY_H_

#include <Arduino.h>

// 按键事件枚举（你可以在主程序中检查这些事件）
enum ButtonEvent {
    EV_NONE = 0,        // 无事件
    EV_CLICK,           // 检测到点按
    EV_LONG_PRESS,      // 检测到长按
    EV_CLICK2,          // 检测到第二个按键的点按
    EV_LONG_PRESS2,      // 检测到第二个按键的长按
    EV_DOUBLE_CLICK1,    // 新增：双击按键1
    EV_DOUBLE_CLICK2,   // 新增：双击按键2
    EV_COMBO_KEYS       // 新增：组合按键
};
// 状态机变量 - 更简洁的设计
typedef struct {
    int state;              // 状态机状态
    unsigned long pressTime; // 按下时间
    bool wasPressed;        // 上次循环的状态
    bool clickHandled;      // 单击已处理
} ButtonState;


void buttonInit();// 初始化按键模块
void buttonReinitPin2(); // 重新初始化按键2（用于休眠唤醒后恢复）
ButtonEvent buttonUpdate(); // 按键状态机更新
void checkDoubleClickTimeout();
ButtonEvent checkDoubleClick(int buttonNum);
ButtonEvent processButton(int buttonPin, ButtonState *btn, int buttonNum);

#endif
