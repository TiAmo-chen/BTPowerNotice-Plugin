#include "BTPowerNoticeItem.h"
#include "Plugin.h"

BTPowerNoticeItem::BTPowerNoticeItem(BTPowerNoticePlugin& plugin)
    : m_plugin(plugin)
{
}

const wchar_t* BTPowerNoticeItem::GetItemName() const
{
    return L"蓝牙电量";
}

const wchar_t* BTPowerNoticeItem::GetItemId() const
{
    return L"BTPowerNotice";
}

const wchar_t* BTPowerNoticeItem::GetItemLableText() const
{
    return L"蓝牙";
}

const wchar_t* BTPowerNoticeItem::GetItemValueText() const
{
    return m_plugin.GetBatteryDisplayText();
}

const wchar_t* BTPowerNoticeItem::GetItemValueSampleText() const
{
    return L"L:50 R:50 C:50";
}
