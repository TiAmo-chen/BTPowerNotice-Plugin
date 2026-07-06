#include "Plugin.h"
#include <chrono>

// ============================================================
// 单例
// ============================================================
BTPowerNoticePlugin& BTPowerNoticePlugin::Instance() {
    static BTPowerNoticePlugin instance;
    return instance;
}

BTPowerNoticePlugin::BTPowerNoticePlugin() {
    m_item = new BTPowerNoticeItem(*this);
    m_displayText = L"等待查询...";
    m_tooltipText = L"蓝牙电量: 等待首次查询...";
}

BTPowerNoticePlugin::~BTPowerNoticePlugin() {
    delete m_item;
}

// ============================================================
// ITMPlugin
// ============================================================
IPluginItem* BTPowerNoticePlugin::GetItem(int index) {
    return (index == 0) ? m_item : nullptr;
}

void BTPowerNoticePlugin::DataRequired() {
    m_bt.StartQuery();
}

const wchar_t* BTPowerNoticePlugin::GetInfo(PluginInfoIndex index) {
    switch (index) {
    case TMI_NAME:        return L"蓝牙电量插件";
    case TMI_DESCRIPTION: return L"显示蓝牙耳机的实时电量信息（左/右/充电盒）\n基于 BTPowerNotice 蓝牙协议逆向工程";
    case TMI_AUTHOR:      return L"BTPowerNotice";
    case TMI_COPYRIGHT:   return L"";
    case TMI_VERSION:     return L"1.0.0";
    case TMI_URL:         return L"";
    default:              return L"";
    }
}

const wchar_t* BTPowerNoticePlugin::GetTooltip() {
    auto text = m_bt.GetFormattedText();
    std::lock_guard<std::mutex> lock(m_mutex);
    m_tooltipText = std::move(text);
    return m_tooltipText.c_str();
}

const wchar_t* BTPowerNoticePlugin::GetBatteryText() {
    auto text = m_bt.GetFormattedText();
    std::lock_guard<std::mutex> lock(m_mutex);
    m_displayText = std::move(text);
    return m_displayText.c_str();
}

bool BTPowerNoticePlugin::HasBatteryData() {
    return m_bt.HasData();
}

// ============================================================
// 导出
// ============================================================
ITMPlugin* TMPluginGetInstance() {
    return &BTPowerNoticePlugin::Instance();
}
