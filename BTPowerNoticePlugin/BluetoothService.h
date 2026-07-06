#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include <thread>
#include <cstdint>
#include <winsock2.h>
#include <ws2bth.h>

// 电池数据
struct BatteryData {
    int leftPercent = -1;   // -1 = 无数据
    int rightPercent = -1;
    int casePercent = -1;
    bool leftCharging = false;
    bool rightCharging = false;
    bool caseCharging = false;
    std::wstring deviceName;
};

class BluetoothService {
public:
    BluetoothService();
    ~BluetoothService();

    void StartQuery();
    std::wstring GetFormattedText() const;
    bool HasData() const;
    void SetDeviceNameHint(const wchar_t* hint);

private:
    void QueryThread();
    bool FindTargetDevice(std::wstring& outName, uint64_t& outAddress);
    bool ConnectDevice(uint64_t address);
    void Disconnect();

    // 注：由于 Windows 宏冲突，用 BtSend/BtRecv 代替 SendMessage/ReceiveMessage
    bool BtSend(uint8_t opcode, uint8_t type, const std::vector<uint8_t>& payload);
    bool BtRecv(uint8_t& opcode, uint8_t& type, std::vector<uint8_t>& payload, int timeoutMs = 10000);

    bool Authenticate();
    bool QueryBattery(BatteryData& outData);

    // SAFER+ 核心
    static int ModPow257(int base, int exp);
    static void GenExpTab(uint8_t table[256]);
    static void GenLogTab(uint8_t table[256], const uint8_t expTab[256]);
    static void GenBias(uint8_t matrix[16][16], const uint8_t expTab[256]);
    static void KeySchedule(const uint8_t key[16], uint8_t keys[17][16],
        const uint8_t bias[16][16], const uint8_t expTab[256], const uint8_t logTab[256]);
    static void SaferEncrypt(const uint8_t pt[16], uint8_t ct[16],
        const uint8_t keys[17][16], const uint8_t expTab[256], const uint8_t logTab[256]);

    static BatteryData ParseBattery(const std::vector<uint8_t>& payload);

    // 成员
    std::atomic<bool> m_isQuerying{ false };
    std::atomic<int64_t> m_lastQueryTime{ 0 };
    mutable std::mutex m_dataMutex;
    BatteryData m_cachedData;
    bool m_hasData = false;
    std::wstring m_deviceNameHint;

    uint64_t m_deviceAddress = 0;
    SOCKET m_socket = INVALID_SOCKET;
    std::vector<uint8_t> m_recvBuf;
    uint8_t m_seqNum = 0;
};
