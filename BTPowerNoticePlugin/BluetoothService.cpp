#include "BluetoothService.h"
#include <bluetoothapis.h>
#include <sstream>
#include <iomanip>
#include <cstring>
#include <chrono>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "Bthprops.lib")

static const GUID SERVICE_UUID = {
    0x0000fd2d, 0x0000, 0x1000, {0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB}
};

enum Opcode : uint8_t {
    OP_GET_DEVICE_INFO = 0x02,
    OP_AUTH_CHALLENGE  = 0x50,
    OP_AUTH_CONFIRM    = 0x51,
};
enum MsgType : uint8_t {
    MT_REQUEST  = 0xC4,
    MT_RESPONSE = 0x04,
};

static const uint8_t MSG_TRAILER = 0xEF;
static const uint8_t MSG_HEADER[] = { 0xFE, 0xDC, 0xBA };

// SAFER+ 常量
static const int SR_ROUNDS = 8;
static const int SR_KEYS = 17;
static const int SR_PATTERN = 0x9999;
static const uint8_t SR_SEQ[16] = {
    0x11, 0x22, 0x33, 0x33, 0x22, 0x11,
    0x11, 0x22, 0x33, 0x33, 0x22, 0x11,
    0x11, 0x22, 0x33, 0x33,
};
static const int SR_C[16][16] = {
    {2,1,1,1,4,2,1,1,2,2,4,2,4,4,16,8},
    {2,1,1,1,4,2,1,1,1,1,2,1,2,2,8,4},
    {1,1,4,2,2,2,4,2,16,8,4,4,2,1,1,1},
    {1,1,4,2,1,1,2,1,8,4,2,2,2,1,1,1},
    {16,8,2,2,4,2,4,4,1,1,4,2,1,1,2,1},
    {8,4,1,1,2,1,2,2,1,1,4,2,1,1,2,1},
    {2,2,4,2,4,4,16,8,2,1,1,1,4,2,1,1},
    {1,1,2,1,2,2,8,4,2,1,1,1,4,2,1,1},
    {4,2,4,4,16,8,2,2,1,1,2,1,1,1,4,2},
    {2,1,2,2,8,4,1,1,1,1,2,1,1,1,4,2},
    {4,4,16,8,1,1,2,1,4,2,1,1,4,2,2,2},
    {2,2,8,4,1,1,2,1,4,2,1,1,2,1,1,1},
    {1,1,2,1,1,1,4,2,4,4,16,8,2,2,4,2},
    {1,1,2,1,1,1,4,2,2,2,8,4,1,1,2,1},
    {4,2,1,1,2,1,1,1,4,2,2,2,16,8,4,4},
    {4,2,1,1,2,1,1,1,2,1,1,1,8,4,2,2},
};

// ============================================================
BluetoothService::BluetoothService() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
}

BluetoothService::~BluetoothService() {
    m_isQuerying = false;
    Disconnect();
    WSACleanup();
}

void BluetoothService::SetDeviceNameHint(const wchar_t* hint) {
    if (hint) m_deviceNameHint = hint;
}

// ============================================================
void BluetoothService::StartQuery() {
    if (m_isQuerying.exchange(true)) return;

    auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    auto last = m_lastQueryTime.load();
    if (now - last < 10LL * 1000000000LL) {
        m_isQuerying = false;
        return;
    }
    m_lastQueryTime = now;
    std::thread(&BluetoothService::QueryThread, this).detach();
}

void BluetoothService::QueryThread() {
    BatteryData data;
    bool ok = false;

    std::wstring devName;
    uint64_t devAddr;
    if (!FindTargetDevice(devName, devAddr)) {
        data.deviceName = L"未找到设备";
        goto done;
    }
    data.deviceName = devName;

    if (!ConnectDevice(devAddr)) {
        data.deviceName = L"连接失败";
        goto done;
    }

    if (!Authenticate()) {
        Disconnect();
        data.deviceName = L"认证失败";
        goto done;
    }

    if (!QueryBattery(data)) {
        Disconnect();
        data.deviceName = L"查询失败";
        goto done;
    }

    Disconnect();
    ok = true;

done:
    if (ok) {
        std::lock_guard<std::mutex> lock(m_dataMutex);
        m_cachedData = data;
        m_hasData = true;
    }
    m_isQuerying = false;
}

std::wstring BluetoothService::GetFormattedText() const {
    std::lock_guard<std::mutex> lock(m_dataMutex);
    if (!m_hasData) return L"蓝牙电量: 等待查询...";

    auto& d = m_cachedData;
    std::wstring l = d.leftPercent >= 0 ? std::to_wstring(d.leftPercent) : L"-";
    std::wstring r = d.rightPercent >= 0 ? std::to_wstring(d.rightPercent) : L"-";
    std::wstring c = d.casePercent >= 0 ? std::to_wstring(d.casePercent) : L"-";
    std::wstring name = d.deviceName.empty() ? L"耳机" : d.deviceName;
    return name + L": L=" + l + L" R=" + r + L" C=" + c;
}

bool BluetoothService::HasData() const {
    std::lock_guard<std::mutex> lock(m_dataMutex);
    return m_hasData;
}

// ============================================================
// 设备枚举
// ============================================================
bool BluetoothService::FindTargetDevice(std::wstring& outName, uint64_t& outAddress) {
    BLUETOOTH_DEVICE_SEARCH_PARAMS sp = { 0 };
    sp.dwSize = sizeof(sp);
    sp.fReturnAuthenticated = TRUE;
    sp.fReturnRemembered = TRUE;
    sp.fReturnConnected = TRUE;
    sp.fReturnUnknown = FALSE;
    sp.fIssueInquiry = FALSE;
    sp.cTimeoutMultiplier = 0;
    sp.hRadio = NULL;

    BLUETOOTH_DEVICE_INFO di = { 0 };
    di.dwSize = sizeof(di);

    static const wchar_t* kw[] = { L"AirDots", L"Redmi", L"Buds", L"Mi" };

    HBLUETOOTH_DEVICE_FIND hf = BluetoothFindFirstDevice(&sp, &di);
    if (!hf) return false;

    bool found = false;
    do {
        std::wstring name(di.szName);
        bool match = false;
        if (!m_deviceNameHint.empty()) {
            match = (name.find(m_deviceNameHint) != std::wstring::npos);
        } else {
            for (int i = 0; i < 4; i++) {
                if (name.find(kw[i]) != std::wstring::npos) { match = true; break; }
            }
        }
        if (match) {
            outName = name;
            outAddress = di.Address.ullLong;
            found = true;
            break;
        }
    } while (BluetoothFindNextDevice(hf, &di));

    BluetoothFindDeviceClose(hf);
    return found;
}

// ============================================================
// RFCOMM
// ============================================================
bool BluetoothService::ConnectDevice(uint64_t address) {
    m_socket = socket(AF_BTH, SOCK_STREAM, BTHPROTO_RFCOMM);
    if (m_socket == INVALID_SOCKET) return false;

    int timeout = 10000;
    setsockopt(m_socket, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
    setsockopt(m_socket, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeout, sizeof(timeout));

    SOCKADDR_BTH bth = { 0 };
    bth.addressFamily = AF_BTH;
    bth.btAddr = address;
    bth.serviceClassId = SERVICE_UUID;
    bth.port = 0;

    if (connect(m_socket, (SOCKADDR*)&bth, sizeof(bth)) == SOCKET_ERROR) {
        closesocket(m_socket);
        m_socket = INVALID_SOCKET;
        return false;
    }

    m_recvBuf.clear();
    m_seqNum = 0;
    return true;
}

void BluetoothService::Disconnect() {
    if (m_socket != INVALID_SOCKET) {
        closesocket(m_socket);
        m_socket = INVALID_SOCKET;
    }
    m_recvBuf.clear();
}

// ============================================================
// 协议编解码
// ============================================================
static void EncodeLen(uint16_t len, uint8_t out[2]) {
    out[0] = (uint8_t)(len >> 8);
    out[1] = (uint8_t)(len & 0xFF);
}

static uint16_t DecodeLen(const uint8_t in[2]) {
    return (uint16_t)((in[0] << 8) | in[1]);
}

bool BluetoothService::BtSend(uint8_t opcode, uint8_t type, const std::vector<uint8_t>& payload) {
    if (m_socket == INVALID_SOCKET) return false;

    bool isReq = (type & 0x40) != 0;
    int lv = (int)payload.size() + (isReq ? 1 : 2);

    std::vector<uint8_t> f;
    f.insert(f.end(), MSG_HEADER, MSG_HEADER + 3);
    f.push_back(type);
    f.push_back(opcode);
    uint8_t lenBE[2];
    EncodeLen((uint16_t)lv, lenBE);
    f.push_back(lenBE[0]);
    f.push_back(lenBE[1]);
    if (!isReq) f.push_back(0x00);
    f.push_back(m_seqNum++);
    f.insert(f.end(), payload.begin(), payload.end());
    f.push_back(MSG_TRAILER);

    int sent = send(m_socket, (const char*)f.data(), (int)f.size(), 0);
    return sent == (int)f.size();
}

bool BluetoothService::BtRecv(uint8_t& opcode, uint8_t& type, std::vector<uint8_t>& payload, int timeoutMs) {
    if (m_socket == INVALID_SOCKET) return false;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    uint8_t tmp[4096];

    while (true) {
        // 尝试从缓冲区解析
        if (m_recvBuf.size() >= 7) {
            size_t hp = (size_t)-1;
            for (size_t i = 0; i <= m_recvBuf.size() - 3; i++) {
                if (memcmp(&m_recvBuf[i], MSG_HEADER, 3) == 0) { hp = i; break; }
            }
            if (hp != (size_t)-1 && m_recvBuf.size() >= hp + 7) {
                type = m_recvBuf[hp + 3];
                opcode = m_recvBuf[hp + 4];
                uint16_t msgLen = DecodeLen(&m_recvBuf[hp + 5]);
                int totalLen = 7 + msgLen + 1;

                if (m_recvBuf.size() >= hp + totalLen) {
                    if (m_recvBuf[hp + totalLen - 1] == MSG_TRAILER) {
                        bool isResp = (type & 0x40) == 0;
                        int seqOff = (int)(hp + 7);
                        int payOff = seqOff + (isResp ? 2 : 1);
                        int payLen = msgLen - (isResp ? 2 : 1);

                        if (payLen > 0)
                            payload.assign(m_recvBuf.begin() + payOff, m_recvBuf.begin() + payOff + payLen);
                        else
                            payload.clear();

                        m_recvBuf.erase(m_recvBuf.begin(), m_recvBuf.begin() + hp + totalLen);
                        return true;
                    } else {
                        m_recvBuf.erase(m_recvBuf.begin(), m_recvBuf.begin() + hp + 1);
                        continue;
                    }
                }
            }
        }

        if (std::chrono::steady_clock::now() >= deadline) {
            m_recvBuf.clear();
            return false;
        }

        int r = recv(m_socket, (char*)tmp, sizeof(tmp), 0);
        if (r <= 0) { m_recvBuf.clear(); return false; }
        m_recvBuf.insert(m_recvBuf.end(), tmp, tmp + r);
    }
}

// ============================================================
// SAFER+ 核心算法
// ============================================================
int BluetoothService::ModPow257(int base, int exp) {
    if (exp == 0) return 1;
    long long r = 1, b = base % 257;
    while (exp > 0) {
        if (exp & 1) r = (r * b) % 257;
        b = (b * b) % 257;
        exp >>= 1;
    }
    return (int)r;
}

void BluetoothService::GenExpTab(uint8_t t[256]) {
    for (int i = 0; i < 256; i++) {
        int v = ModPow257(45, i);
        t[i] = (uint8_t)((i == 128 || v == 256) ? 0 : v);
    }
}

void BluetoothService::GenLogTab(uint8_t t[256], const uint8_t expTab[256]) {
    t[0] = 128;
    for (int i = 1; i < 256; i++) {
        int v = ModPow257(45, i);
        if (v != 256) t[v] = (uint8_t)i;
    }
}

void BluetoothService::GenBias(uint8_t m[16][16], const uint8_t expTab[256]) {
    for (int i = 0; i < 16; i++) {
        for (int j = 0; j < 16; j++) {
            int e = 17 * (i + 2) + (j + 1);
            int inner = ModPow257(45, e);
            // inner 范围 0-256, BigInteger.ModPow(45, inner, 257)
            int inner2 = (inner >= 256) ? 0 : inner;
            int v;
            if (inner2 == 0) v = 1; // 45^0 = 1
            else v = ModPow257(45, inner2);
            m[i][j] = (uint8_t)((v >= 256) ? 0 : v);
        }
    }
}

void BluetoothService::KeySchedule(const uint8_t key[16], uint8_t keys[17][16],
    const uint8_t bias[16][16], const uint8_t expTab[256], const uint8_t logTab[256])
{
    uint8_t kc[16];
    memcpy(kc, key, 16);
    kc[15] ^= 6;
    memcpy(keys[0], kc, 16);

    uint8_t r[17];
    memcpy(r, kc, 16);
    uint8_t x = 0;
    for (int i = 0; i < 16; i++) x ^= kc[i];
    r[16] = x;

    for (int ki = 1; ki < SR_KEYS; ki++) {
        for (int i = 0; i < 17; i++)
            r[i] = (uint8_t)((r[i] >> 5) | (r[i] << 3));
        for (int i = 0; i < 16; i++) {
            int idx = (ki + i) % 17;
            keys[ki][i] = (uint8_t)(r[idx] + bias[ki - 1][i]);
        }
    }
}

void BluetoothService::SaferEncrypt(const uint8_t pt[16], uint8_t ct[16],
    const uint8_t keys[17][16], const uint8_t expTab[256], const uint8_t logTab[256])
{
    uint8_t state[16];
    memcpy(state, pt, 16);

    for (int rnd = 0; rnd < SR_ROUNDS; rnd++) {
        if (rnd == 2) {
            for (int i = 0; i < 16; i++) {
                if ((1 << i) & SR_PATTERN) state[i] ^= pt[i];
                else state[i] = (uint8_t)(state[i] + pt[i]);
            }
        }

        const uint8_t* k1 = keys[rnd * 2];
        for (int i = 0; i < 16; i++) {
            if ((1 << i) & SR_PATTERN) state[i] ^= k1[i];
            else state[i] = (uint8_t)(state[i] + k1[i]);
        }

        for (int i = 0; i < 16; i++) {
            if ((1 << i) & SR_PATTERN) state[i] = expTab[state[i]];
            else state[i] = logTab[state[i]];
        }

        const uint8_t* k2 = keys[rnd * 2 + 1];
        for (int i = 0; i < 16; i++) {
            if ((1 << i) & SR_PATTERN) state[i] = (uint8_t)(k2[i] + state[i]);
            else state[i] ^= k2[i];
        }

        uint8_t cp[16];
        memcpy(cp, state, 16);
        for (int i = 0; i < 16; i++) {
            int sum = 0;
            for (int j = 0; j < 16; j++)
                sum += SR_C[i][j] * (int8_t)cp[j];
            state[i] = (uint8_t)(int8_t)sum;
        }
    }

    const uint8_t* fk = keys[16];
    for (int i = 0; i < 16; i++) {
        if ((1 << i) & SR_PATTERN) state[i] ^= fk[i];
        else state[i] = (uint8_t)(fk[i] + state[i]);
    }

    memcpy(ct, state, 16);
}

// ============================================================
// 认证流程
// ============================================================
bool BluetoothService::Authenticate() {
    uint8_t expTab[256], logTab[256], bias[16][16];
    GenExpTab(expTab);
    GenLogTab(logTab, expTab);
    GenBias(bias, expTab);

    uint8_t phoneChal[16];
    for (int i = 0; i < 16; i++) phoneChal[i] = (uint8_t)(rand() & 0xFF);

    std::vector<uint8_t> p1 = { 0x01 };
    p1.insert(p1.end(), phoneChal, phoneChal + 16);
    if (!BtSend(OP_AUTH_CHALLENGE, MT_REQUEST, p1)) return false;

    bool authOk = false;
    for (int it = 0; it < 10 && !authOk; it++) {
        uint8_t ro, rt;
        std::vector<uint8_t> rp;
        if (!BtRecv(ro, rt, rp, 10000)) return false;
        bool isResp = (rt & 0x40) == 0;

        if (ro == OP_AUTH_CHALLENGE) {
            if (isResp) {
                if (!BtSend(OP_AUTH_CONFIRM, MT_REQUEST, { 0x01, 0x00 })) return false;
            } else {
                if (rp.size() < 17) return false;
                uint8_t earbudChal[16];
                memcpy(earbudChal, &rp[1], 16);

                uint8_t ks[17][16];
                KeySchedule(earbudChal, ks, bias, expTab, logTab);
                uint8_t resp[16];
                SaferEncrypt(SR_SEQ, resp, ks, expTab, logTab);

                std::vector<uint8_t> cr = { 0x01 };
                cr.insert(cr.end(), resp, resp + 16);
                if (!BtSend(OP_AUTH_CHALLENGE, MT_RESPONSE, cr)) return false;
            }
        } else if (ro == OP_AUTH_CONFIRM) {
            if (!isResp) {
                if (!BtSend(OP_AUTH_CONFIRM, MT_RESPONSE, { 0x01 })) return false;
                authOk = true;
            }
        } else if (ro == OP_GET_DEVICE_INFO) {
            authOk = true;
        }
    }
    return authOk;
}

// ============================================================
// 电池查询
// ============================================================
bool BluetoothService::QueryBattery(BatteryData& outData) {
    if (!BtSend(OP_GET_DEVICE_INFO, MT_REQUEST, { 0xFF, 0xFF, 0xFF, 0xFF }))
        return false;

    for (int i = 0; i < 10; i++) {
        uint8_t ro, rt;
        std::vector<uint8_t> rp;
        if (!BtRecv(ro, rt, rp, 10000)) return false;

        if (ro == OP_GET_DEVICE_INFO) {
            outData = ParseBattery(rp);
            return outData.leftPercent >= 0 || outData.rightPercent >= 0 || outData.casePercent >= 0;
        } else {
            if (rt & 0x40)
                BtSend(ro, MT_RESPONSE, {});
        }
    }
    return false;
}

// ============================================================
// TLV 电池解析
// ============================================================
BatteryData BluetoothService::ParseBattery(const std::vector<uint8_t>& payload) {
    BatteryData r;
    size_t off = 0;
    while (off + 2 <= payload.size()) {
        uint8_t len = payload[off];
        uint8_t idx = payload[off + 1];
        if (len < 1 || off + 1 + len > payload.size()) break;
        int dl = len - 1;
        if (dl <= 0) { off += 1 + len; continue; }
        if (idx == 0x07 && dl >= 3) {
            auto pct = [](uint8_t raw) { return (raw == 0xFF) ? -1 : (int)(raw & 0x7F); };
            auto chg = [](uint8_t raw) { return (raw != 0xFF) && (raw & 0x80); };
            r.leftPercent = pct(payload[off + 2]);
            r.leftCharging = chg(payload[off + 2]);
            r.rightPercent = pct(payload[off + 3]);
            r.rightCharging = chg(payload[off + 3]);
            r.casePercent = pct(payload[off + 4]);
            r.caseCharging = chg(payload[off + 4]);
        }
        off += 1 + len;
    }
    return r;
}
