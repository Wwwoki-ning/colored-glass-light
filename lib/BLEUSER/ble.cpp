#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEServer.h>
#include "esp_task_wdt.h"  // 看门狗
#include "ble.h"
#include "batcheck.h"
#include "border.h"

// 定义蓝牙服务和特征值的UUID（可以随机生成，但需保持唯一）
#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID_RX "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define CHARACTERISTIC_UUID_TX "beb5483e-36e1-4688-b7f5-ea07361b26a9"

// 设备信息（全局变量，可在其他地方访问）
static String deviceSN = "";          // 设备序列号（从MAC地址生成）
static String deviceName = "";        // 完整设备名称
static String deviceModel = "BOX1";   // 设备型号
static String firmwareVersion = "1.0.0"; // 固件版本

// 全局变量，用于存储从手机接收到的指令
std::string rxValue = "";
bool newCommandReceived = false;

// 蓝牙服务器和特征值指针（用于发送数据）
static BLEServer *pServer = nullptr;
static BLECharacteristic *pTxCharacteristic = nullptr;
static bool isBluetoothConnected = false; // 蓝牙连接状态标志

// ====== 按需蓝牙（省电）状态 ======
static bool s_bleEnabled = false;                 // 是否已初始化BLE栈
static bool s_bleAdvertising = false;             // 是否正在广播
static uint32_t s_pairingWindowEndMs = 0;         // 广播窗口结束时间（millis）
static volatile bool s_disableRequested = false;  // 回调里请求关闭BLE（主循环处理）

// 从MAC地址生成设备SN（最后4字节的十六进制，共8个字符）
String generateDeviceSN() {
    // ESP32-C3 获取蓝牙MAC地址
    uint8_t mac[6];
    esp_err_t err = esp_read_mac(mac, ESP_MAC_BT);
    
    if (err != ESP_OK) {
        // 如果读取失败，使用WiFi MAC作为后备（ESP32-C3通常有相同的MAC）
        err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
        if (err != ESP_OK) {
            Serial.println("[BLE] 警告：无法读取MAC地址，使用默认SN");
            return "00000000"; // 默认SN
        }
    }
    
    // 使用MAC地址的最后4字节生成8位十六进制SN
    char sn[9];
    snprintf(sn, sizeof(sn), "%02X%02X%02X%02X", mac[2], mac[3], mac[4], mac[5]);
    return String(sn);
}

// 获取设备信息（供其他模块调用）
String getDeviceSN() { return deviceSN; }
String getDeviceName() { return deviceName; }
String getDeviceModel() { return deviceModel; }
String getFirmwareVersion() { return firmwareVersion; }

// 回调类：当手机发送数据时触发
class MyCallbacks: public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *pCharacteristic) {
        rxValue = pCharacteristic->getValue();
        if (rxValue.length() > 0) {
            newCommandReceived = true;
            Serial.print("蓝牙收到指令: ");
            Serial.println(rxValue.c_str());
        }
    }
};

// 前置声明
void sendStatusToPhone(const char* status);
static void bleStartAdvertising();
static void bleStopAdvertising();

// 服务器回调类：处理连接和断开事件
class MyServerCallbacks: public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) {
        Serial.println("蓝牙设备已连接");
        isBluetoothConnected = true; // 标记为已连接
        // 低电压保护：蓝牙连接瞬时也会增加负载，电压过低时不要强行唤醒/开机
        float v = readBatteryVoltage();
        if (v > 0 && v < 3200.0f) {
            Serial.printf("[BLE] 连接时电压过低(%.0fmV)，保持休眠/关机态，避免棕断重启\n", v);
            g_systemState = SYS_OFF;
            // 尝试给手机一个明确提示（如果后续notify可用）
            sendStatusToPhone("ERROR:LOW_BAT");
            return;
        }

        // 确保设备处于唤醒状态（蓝牙连接时不应该休眠）
        if (g_systemState == SYS_OFF || isSleeping) {
            Serial.println("[BLE] 蓝牙连接：唤醒设备");
            wakeUp();
            g_systemState = SYS_NORMAL;
        }

        // 已连接：不需要继续广播
        s_bleAdvertising = false;

        // 连接后发送一次完整状态信息，让小程序知道当前状态
        // 注意：此时pTxCharacteristic可能还未初始化，需要延迟发送
        delay(200);
        // 发送连接确认和完整状态
        int batteryPercent = getBatteryPercentage();
        float voltage = readBatteryVoltage();
        char response[128];
        snprintf(response, sizeof(response), 
            "STATUS:P:%d:T:%d:BAT:%d:V:%.0f", 
            g_currentPattern, g_currentTheme, batteryPercent, voltage);
        sendStatusToPhone("OK:CONNECTED");
        delay(50);
        // 发送设备信息（方便小程序识别设备）
        char infoResponse[128];
        snprintf(infoResponse, sizeof(infoResponse), 
            "INFO:SN:%s:NAME:%s:MODEL:%s:FW:%s",
            deviceSN.c_str(), deviceName.c_str(), deviceModel.c_str(), firmwareVersion.c_str());
        sendStatusToPhone(infoResponse);
        delay(30);
        // 发送完整状态
        sendStatusToPhone(response);
        Serial.println("[BLE] 已发送连接确认、设备信息和初始状态");
    }
    
    void onDisconnect(BLEServer* pServer) {
        Serial.println("蓝牙设备已断开");
        isBluetoothConnected = false; // 标记为已断开
        // 省电策略：断开后不自动广播，要求用户再次“按键1双击”才允许连接
        s_pairingWindowEndMs = 0;
        s_disableRequested = true;
    }
};

void setupBluetooth() {
    // 允许重复调用：如果已启用则直接返回
    if (s_bleEnabled) {
        return;
    }
    esp_task_wdt_reset();

    // 生成设备SN（从MAC地址）
    deviceSN = generateDeviceSN();
    deviceName = "WS2812智能灯带-" + deviceSN;
    
    Serial.printf("[BLE] 设备SN: %s\n", deviceSN.c_str());
    Serial.printf("[BLE] 设备名称: %s\n", deviceName.c_str());
    
    // 初始化蓝牙设备（使用带后缀的设备名称）；init 可能耗时，先喂狗
    BLEDevice::init(deviceName.c_str());
    esp_task_wdt_reset();
    
    pServer = BLEDevice::createServer();
    static MyServerCallbacks s_serverCallbacks;
    pServer->setCallbacks(&s_serverCallbacks);
    
    BLEService *pService = pServer->createService(SERVICE_UUID);
    
    // 创建用于接收指令的特征（从手机到ESP32）
    BLECharacteristic *pRxCharacteristic = pService->createCharacteristic(
        CHARACTERISTIC_UUID_RX,
        BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
    );
    static MyCallbacks s_rxCallbacks;
    pRxCharacteristic->setCallbacks(&s_rxCallbacks);
    
    // 创建用于发送状态的特征（从ESP32到手机）
    pTxCharacteristic = pService->createCharacteristic(
        CHARACTERISTIC_UUID_TX,
        BLECharacteristic::PROPERTY_NOTIFY | BLECharacteristic::PROPERTY_READ
    );
    
    pService->start();
    
    // 开始广播，等待手机连接
    BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(SERVICE_UUID);
    pAdvertising->setScanResponse(true);
    pAdvertising->setMinPreferred(0x06);  // 有助于iPhone连接
    pAdvertising->setMinPreferred(0x12);
    
    // 添加Manufacturer Specific Data（可选，包含设备SN等信息）
    // Company ID: 0x02E5 (Espressif Systems)
    // 数据格式: [CompanyID(2字节)] [SN长度(1字节)] [SN(最多8字节)] [Model长度(1字节)] [Model(最多8字节)]
    uint8_t manufacturerData[20];
    manufacturerData[0] = 0xE5;  // Company ID 低字节
    manufacturerData[1] = 0x02;  // Company ID 高字节
    
    int pos = 2;
    // SN字段
    uint8_t snLen = min(8, (int)deviceSN.length());
    manufacturerData[pos++] = snLen;
    for (int i = 0; i < snLen; i++) {
        manufacturerData[pos++] = deviceSN.charAt(i);
    }
    
    // Model字段
    uint8_t modelLen = min(8, (int)deviceModel.length());
    manufacturerData[pos++] = modelLen;
    for (int i = 0; i < modelLen; i++) {
        manufacturerData[pos++] = deviceModel.charAt(i);
    }
    
    // 设置Manufacturer Data（包含设备SN和Model信息）
    BLEAdvertisementData advertisementData;
    std::string manuData((char*)manufacturerData, pos);
    advertisementData.setManufacturerData(manuData);
    pAdvertising->setAdvertisementData(advertisementData);
    
    BLEDevice::startAdvertising();
    esp_task_wdt_reset();
    s_bleEnabled = true;
    s_bleAdvertising = true;
    Serial.printf("[BLE] 蓝牙已启动并开始广播，设备名称: %s\n", deviceName.c_str());
}

// 发送状态数据到手机（通过TX特征值）
void sendStatusToPhone(const char* status) {
    // 只有在蓝牙连接时才发送
    if (isBluetoothConnected && pTxCharacteristic != nullptr && pServer != nullptr) {
        // 检查是否真的有客户端连接
        if (pServer->getConnId() >= 0) {
            pTxCharacteristic->setValue(status);
            pTxCharacteristic->notify();
            delay(10); // 短暂延时确保数据发送
            Serial.printf("[BLE] 发送状态: %s\n", status);
        }
    }
}

// 检查蓝牙连接状态（供其他模块调用）
bool isBluetoothConnectedCheck() {
    return isBluetoothConnected && pServer != nullptr && pServer->getConnId() >= 0;
}

bool isBluetoothEnabled() {
    return s_bleEnabled;
}

static void bleStartAdvertising() {
    if (!s_bleEnabled) return;
    if (isBluetoothConnectedCheck()) return;
    BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
    if (pAdvertising != nullptr) {
        pAdvertising->start();
        esp_task_wdt_reset();
        s_bleAdvertising = true;
        Serial.println("[BLE] 开始广播（按需窗口）");
    }
}

static void bleStopAdvertising() {
    if (!s_bleEnabled) return;
    BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
    if (pAdvertising != nullptr) {
        pAdvertising->stop();
    }
    s_bleAdvertising = false;
}

void bluetoothStartPairingWindow(uint32_t windowMs) {
    esp_task_wdt_reset();
    // 电压太低时拒绝开启广播，避免开启BLE导致掉压/复位
    float v = readBatteryVoltage();
    if (v > 0 && v < 3200.0f) {
        Serial.printf("[BLE] 电压过低(%.0fmV)，拒绝开启广播窗口\n", v);
        return;
    }

    if (!s_bleEnabled) {
        // 仅首次或上电后第一次开广播时 init；断开后再次开广播不再 init，避免 deinit→init 卡死
        delay(80);
        esp_task_wdt_reset();
        esp_task_wdt_delete(NULL);
        setupBluetooth();
        esp_task_wdt_add(NULL);
    }
    esp_task_wdt_reset();

    s_pairingWindowEndMs = millis() + windowMs;
    bleStartAdvertising();
    esp_task_wdt_reset();
    Serial.printf("[BLE] 已开启广播窗口：%lums\n", (unsigned long)windowMs);
}

void bluetoothStop() {
    if (!s_bleEnabled) return;

    // 仅当仍认为已连接时才主动 disconnect，避免手机已断开后再次 disconnect 导致 BT_APPL: Unknown connection ID
    if (pServer != nullptr && isBluetoothConnected) {
        int connId = pServer->getConnId();
        if (connId >= 0) {
            pServer->disconnect(connId);
            esp_task_wdt_reset();
        }
    }
    isBluetoothConnected = false;

    bleStopAdvertising();
    s_bleAdvertising = false;
    s_pairingWindowEndMs = 0;
    s_disableRequested = false;

    // 不断开 BLE 栈：deinit 后再次 init 会卡死，无法二次连接。只停广播，再次双击时仅 startAdvertising 即可。
    // 代价：断开后电流仍约 0.3（BLE 控制器未关），若需省电可关机后再开。
    Serial.println("[BLE] 已停止广播（再次双击可重新开启连接窗口）");
}

void bluetoothUpdate() {
    // 回调请求关闭：在主循环里执行更安全
    if (s_disableRequested) {
        s_disableRequested = false;
        if (!isBluetoothConnectedCheck()) {
            bluetoothStop();
        }
        return;
    }

    if (!s_bleEnabled) return;
    if (isBluetoothConnectedCheck()) return;
    if (s_pairingWindowEndMs == 0) return;

    uint32_t now = millis();
    if ((int32_t)(now - s_pairingWindowEndMs) >= 0) {
        Serial.println("[BLE] 广播窗口到期，关闭BLE");
        bluetoothStop();
    }
}

// 命令处理互斥标志（防止命令处理冲突）
static bool isProcessingCommand = false;
static uint32_t s_processingStartMs = 0;
const uint32_t COMMAND_PROCESS_TIMEOUT_MS = 2000; // 单条命令处理超时，超时则强制释放

void handleBluetoothCommand() {
    // BLE未启用时直接返回（省电/避免误用）
    if (!s_bleEnabled) return;
    if (!newCommandReceived) return;
    
    // 喂看门狗
    esp_task_wdt_reset();
    
    // 若标志被占用过久（异常未释放），强制释放以免后续命令永远被跳过
    if (isProcessingCommand) {
        uint32_t now = millis();
        if ((now - s_processingStartMs) >= COMMAND_PROCESS_TIMEOUT_MS) {
            Serial.println("[BLE] 命令处理超时，强制释放");
            isProcessingCommand = false;
        } else {
            Serial.println("[BLE] 警告：上一个命令正在处理，跳过本次命令（保留当前命令下次处理）");
            // 不清空 newCommandReceived/rxValue，保留当前命令，下一轮再处理
            return;
        }
    }
    
    isProcessingCommand = true;
    s_processingStartMs = millis();
    
    // 立即复制并消费当前命令，避免处理过程中回调写入新命令被覆盖
    String cmdStr = String(rxValue.c_str());
    newCommandReceived = false;
    rxValue = "";
    
    cmdStr.trim(); // 去除前后空格
    cmdStr.toUpperCase(); // 转换为大写
    
    if (cmdStr.length() == 0) {
        isProcessingCommand = false;
        return;
    }
    
    // 指令格式说明：
    // P:模式号 - 切换动画模式 (0-4)
    // T:主题号 - 切换颜色主题 (0-2: 冷色/暖色/自定义)
    // C:H,S,V - 设置自定义颜色 HSV格式 (0-255,0-255,0-255)
    // Q - 查询电量
    // V - 进入电量显示模式
    // INFO - 查询设备信息（SN、名称、型号、固件版本）
    // STATUS - 查询完整状态
    // B:亮度值 - 设置亮度 (0-255)
    
    char cmd = cmdStr[0];
    String valueStr = "";
    if (cmdStr.length() > 2 && cmdStr[1] == ':') {
        valueStr = cmdStr.substring(2); // 跳过"X:"
    }
    
    switch(cmd) {
        case 'S': // 关机 SysOff（小程序色盘中心“关闭灯光”下发）
            if (cmdStr == "S" || cmdStr.startsWith("SYSOFF")) {
                g_systemState = SYS_OFF;
                sendStatusToPhone("OK:SLEEP");
                Serial.println("[BLE] 收到关机命令，进入休眠");
            } else {
                sendStatusToPhone("ERROR:未知命令");
            }
            break;

        case 'P': // 切换动画模式 Pattern
            {
                int value = valueStr.toInt();
                if(value >= 0 && value < PATTERN_MAX) {
                    g_currentPattern = (PatternMode)value;
                    g_stateChanged = true;
                    Serial.printf("[BLE] 切换模式至: %d\n", value);
                    // 发送确认消息
                    char response[32];
                    snprintf(response, sizeof(response), "OK:P:%d", value);
                    sendStatusToPhone(response);
                } else {
                    sendStatusToPhone("ERROR:无效模式号");
                }
            }
            break;
            
        case 'T': // 切换颜色主题 Theme
            {
                int value = valueStr.toInt();
                if(value >= 0 && value < THEME_MAX) {
                    g_currentTheme = (ColorTheme)value;
                    g_stateChanged = true;
                    Serial.printf("[BLE] 切换主题至: %d\n", value);
                    char response[32];
                    snprintf(response, sizeof(response), "OK:T:%d", value);
                    sendStatusToPhone(response);
                } else {
                    sendStatusToPhone("ERROR:无效主题号");
                }
            }
            break;
            
        case 'C': // 自定义颜色 Custom Color (格式: "C:H,S,V")
            {
                int firstComma = valueStr.indexOf(',');
                int secondComma = valueStr.indexOf(',', firstComma+1);
                if(firstComma != -1 && secondComma != -1) {
                    uint8_t h = valueStr.substring(0, firstComma).toInt();
                    uint8_t s = valueStr.substring(firstComma+1, secondComma).toInt();
                    uint8_t v = valueStr.substring(secondComma+1).toInt();
                    
                    // 设置自定义颜色
                    setCustomColor(h, s, v);
                    
                    Serial.printf("[BLE] 设置自定义颜色 HSV: %d, %d, %d\n", h, s, v);
                    char response[64];
                    snprintf(response, sizeof(response), "OK:C:%d,%d,%d", h, s, v);
                    sendStatusToPhone(response);
                } else {
                    sendStatusToPhone("ERROR:颜色格式错误");
                }
            }
            break;
            
        case 'Q': // 查询电量 Query Battery
            {
                // 在电量显示模式下，拒绝处理Q命令，避免ADC访问冲突
                if (g_systemState == SYS_SHOW_BATTERY) {
                    Serial.println("[BLE] 警告：电量显示模式下拒绝Q命令，避免冲突");
                    sendStatusToPhone("ERROR:设备忙碌，电量显示中");
                    break;
                }
                
                int batteryPercent = getBatteryPercentage();
                float voltage = readBatteryVoltage();
                char response[64];
                snprintf(response, sizeof(response), "BATTERY:%d:%.0f", batteryPercent, voltage);
                sendStatusToPhone(response);
                Serial.printf("[BLE] 查询电量: %d%%, %.0fmV\n", batteryPercent, voltage);
            }
            break;
            
        case 'V': // 进入电量显示模式 View Battery
            {
                // 如果已经在电量显示模式，拒绝重复命令
                if (g_systemState == SYS_SHOW_BATTERY) {
                    Serial.println("[BLE] 警告：已在电量显示模式，拒绝重复V命令");
                    sendStatusToPhone("ERROR:已在电量显示模式");
                    break;
                }
                
                Serial.println("[BLE] 蓝牙命令：进入电量显示模式");
                // 先读取电量，再切换状态（避免状态切换后ADC访问冲突）
                int batteryPercent = getBatteryPercentage();
                float voltage = readBatteryVoltage();
                
                // 切换状态
                g_systemState = SYS_SHOW_BATTERY;
                g_batteryShowState = BATTERY_SHOW_IDLE; // 重置电量显示状态
                
                // 发送响应
                sendStatusToPhone("OK:SHOW_BATTERY");
                delay(50);
                
                // 发送电量信息
                char response[64];
                snprintf(response, sizeof(response), "BATTERY:%d:%.0f", batteryPercent, voltage);
                sendStatusToPhone(response);
                Serial.printf("[BLE] 已切换到电量显示模式，电量: %d%%, %.0fmV\n", batteryPercent, voltage);
            }
            break;
            
        case 'B': // 设置亮度 Brightness（最大 230，便于验证/省电）
            {
                int value = valueStr.toInt();
                if(value >= 0 && value <= 255) {
                    const int MAX_BRIGHTNESS = 230;
                    if(value > MAX_BRIGHTNESS) value = MAX_BRIGHTNESS;
                    FastLED.setBrightness((uint8_t)value);
                    Serial.printf("[BLE] 设置亮度: %d\n", value);
                    char response[32];
                    snprintf(response, sizeof(response), "OK:B:%d", value);
                    sendStatusToPhone(response);
                } else {
                    sendStatusToPhone("ERROR:亮度值无效");
                }
            }
            break;
            
        default:
            // 检查是否是INFO命令
            if (cmdStr.startsWith("INFO")) {
                char response[128];
                snprintf(response, sizeof(response), 
                    "INFO:SN:%s:NAME:%s:MODEL:%s:FW:%s",
                    deviceSN.c_str(), deviceName.c_str(), deviceModel.c_str(), firmwareVersion.c_str());
                sendStatusToPhone(response);
                Serial.printf("[BLE] 返回设备信息: SN=%s, NAME=%s, MODEL=%s, FW=%s\n", 
                    deviceSN.c_str(), deviceName.c_str(), deviceModel.c_str(), firmwareVersion.c_str());
            }
            // 检查是否是STATUS命令
            else if (cmdStr.startsWith("STATUS")) {
                // 在电量显示模式下，使用缓存值或返回错误，避免ADC冲突
                if (g_systemState == SYS_SHOW_BATTERY) {
                    Serial.println("[BLE] 警告：电量显示模式下STATUS命令使用缓存值");
                    // 使用电量显示时计算的值（避免重复读取ADC）
                    int batteryPercent = g_batteryShowPercent; // 使用显示模式下的缓存值
                    float voltage = readBatteryVoltage(); // 仍然需要读取电压，但已加保护
                    char response[128];
                    snprintf(response, sizeof(response), 
                        "STATUS:P:%d:T:%d:BAT:%d:V:%.0f", 
                        g_currentPattern, g_currentTheme, batteryPercent, voltage);
                    sendStatusToPhone(response);
                    Serial.println("[BLE] 返回完整状态（使用缓存电量值）");
                } else {
                    // 正常模式下正常读取
                    int batteryPercent = getBatteryPercentage();
                    float voltage = readBatteryVoltage();
                    char response[128];
                    snprintf(response, sizeof(response), 
                        "STATUS:P:%d:T:%d:BAT:%d:V:%.0f", 
                        g_currentPattern, g_currentTheme, batteryPercent, voltage);
                    sendStatusToPhone(response);
                    Serial.println("[BLE] 返回完整状态");
                }
            } else {
                Serial.printf("[BLE] 未知命令: %s\n", cmdStr.c_str());
                sendStatusToPhone("ERROR:未知命令");
            }
            break;
    }
    
    newCommandReceived = false;
    rxValue = "";
    isProcessingCommand = false; // 命令处理完成，释放标志
}