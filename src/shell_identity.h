#pragma once
#include "resource.h"
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>

namespace sori {
class Store;
void refreshShellIconOnUpgrade(Store& store);
inline constexpr wchar_t appUserModelId[]=L"SoriPlayer.Local.Sori";
inline HRESULT setShellString(IPropertyStore* store,REFPROPERTYKEY key,const wchar_t* text) {
    PROPVARIANT value{};
    HRESULT hr=text?InitPropVariantFromString(text,&value):S_OK;
    if(SUCCEEDED(hr)) hr=store->SetValue(key,value);
    PropVariantClear(&value);
    return hr;
}
HICON playerIcon(HINSTANCE instance,int metric,UINT dpi);
void setWindowIcons(HWND hwnd,UINT dpi);
void setTaskbarIdentity(HWND hwnd,bool active);
}
