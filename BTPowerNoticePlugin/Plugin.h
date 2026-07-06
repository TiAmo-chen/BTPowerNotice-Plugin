#pragma once
#include "PluginInterface.h"
#include "BluetoothService.h"
#include <string>
#include <mutex>
#include <thread>
#include <atomic>

class BTPowerNoticeItem;

// ============================================================
// 原生 C++ 插件主类（纯原生，零 .NET 依赖）
// ============================================================
class BTPowerNoticePlugin : public ITMPlugin {
public:
    static BTPowerNoticePlugin& Instance();

    // ITMPlugin
    virtual int GetAPIVersion() const override { return 7; }
    virtual IPluginItem* GetItem(int index) override;
    virtual void DataRequired() override;
    virtual const wchar_t* GetInfo(PluginInfoIndex index) override;
    virtual const wchar_t* GetTooltipInfo() override { return GetTooltip(); }

    // 供 IPluginItem 调用
    const wchar_t* GetBatteryText();
    bool HasBatteryData();

private:
    BTPowerNoticePlugin();
    ~BTPowerNoticePlugin();
    BTPowerNoticePlugin(const BTPowerNoticePlugin&) = delete;
    BTPowerNoticePlugin& operator=(const BTPowerNoticePlugin&) = delete;

    const wchar_t* GetTooltip();

    BTPowerNoticeItem* m_item = nullptr;
    BluetoothService m_bt;
    std::wstring m_displayText;
    std::wstring m_tooltipText;
    std::mutex m_mutex;
};

// ============================================================
// 显示项目
// ============================================================
class BTPowerNoticeItem : public IPluginItem {
public:
    BTPowerNoticeItem(BTPowerNoticePlugin& plugin) : m_plugin(plugin) {}
    virtual const wchar_t* GetItemName() const override { return L"蓝牙电量"; }
    virtual const wchar_t* GetItemId() const override { return L"BTPowerNotice"; }
    virtual const wchar_t* GetItemLableText() const override { return L"蓝牙"; }
    virtual const wchar_t* GetItemValueText() const override { return m_plugin.GetBatteryText(); }
    virtual const wchar_t* GetItemValueSampleText() const override { return L"L:50 R:50 C:50"; }
private:
    BTPowerNoticePlugin& m_plugin;
};

// ============================================================
// 原生 DLL 导出
// ============================================================
#ifdef __cplusplus
extern "C" {
#endif
    __declspec(dllexport) ITMPlugin* TMPluginGetInstance();
#ifdef __cplusplus
}
#endif
