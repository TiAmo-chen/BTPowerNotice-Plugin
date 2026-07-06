#pragma once
#include "PluginInterface.h"

class BTPowerNoticePlugin;

class BTPowerNoticeItem : public IPluginItem
{
public:
    BTPowerNoticeItem(BTPowerNoticePlugin& plugin);

    virtual const wchar_t* GetItemName() const override;
    virtual const wchar_t* GetItemId() const override;
    virtual const wchar_t* GetItemLableText() const override;
    virtual const wchar_t* GetItemValueText() const override;
    virtual const wchar_t* GetItemValueSampleText() const override;

private:
    BTPowerNoticePlugin& m_plugin;
};
