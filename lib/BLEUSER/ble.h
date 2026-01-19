#ifndef __BLE_H_
#define __BLE_H_
#include "border.h"

void setupBluetooth();
void handleBluetoothCommand();
void sendStatusToPhone(const char* status); // 发送状态到手机（供其他模块调用）
bool isBluetoothConnectedCheck(); // 检查蓝牙连接状态

// 按需启用蓝牙：默认不广播，只有用户触发后短时间可连接
void bluetoothStartPairingWindow(uint32_t windowMs = 60000); // 开启广播窗口（到期自动关闭BLE）
void bluetoothStop();                                       // 立即关闭BLE（停止广播并释放资源）
void bluetoothUpdate();                                     // 主循环周期调用，用于超时自动关闭
bool isBluetoothEnabled();                                  // BLE是否已启用（初始化过）

// 设备信息查询（供其他模块调用）
String getDeviceSN();        // 获取设备序列号
String getDeviceName();      // 获取完整设备名称
String getDeviceModel();     // 获取设备型号
String getFirmwareVersion(); // 获取固件版本


#endif