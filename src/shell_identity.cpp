#include "shell_identity.h"
#include "model.h"
#include <shlobj.h>
#include <wrl/client.h>
#include <string>

namespace sori {
void refreshShellIconOnUpgrade(Store& store) {
    // Explorer may keep its old 48px image for the default EXE icon even for
    // new shortcuts. Per-item notifications did not invalidate that entry.
    if(store.updateShellIcon(SORI_ICON_HASH))
        SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST|SHCNF_FLUSHNOWAIT,nullptr,nullptr);
}
HICON playerIcon(HINSTANCE instance,int metric,UINT dpi) {
    int side=GetSystemMetricsForDpi(metric,dpi);
    return HICON(LoadImageW(instance,MAKEINTRESOURCEW(IDI_SORI),IMAGE_ICON,side,side,LR_SHARED));
}
void setWindowIcons(HWND hwnd,UINT dpi) {
    auto instance=reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd,GWLP_HINSTANCE));
    // Both handles come from the shared resource cache, including after a DPI change.
    if(auto large=playerIcon(instance,SM_CXICON,dpi))
        SendMessageW(hwnd,WM_SETICON,ICON_BIG,LPARAM(large));
    if(auto smallIcon=playerIcon(instance,SM_CXSMICON,dpi))
        SendMessageW(hwnd,WM_SETICON,ICON_SMALL,LPARAM(smallIcon));
}
void setTaskbarIdentity(HWND hwnd,bool active) {
    Microsoft::WRL::ComPtr<IPropertyStore> store;
    if(FAILED(SHGetPropertyStoreForWindow(hwnd,IID_PPV_ARGS(&store)))) return;
    auto set=[&](REFPROPERTYKEY key,const wchar_t* text){return setShellString(store.Get(),key,text);};
    if(active) {
        std::wstring path(32768,L'\0');
        DWORD length=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
        if(!length||length>=path.size()) return;
        path.resize(length);
        // Store the three relaunch values before publishing the window app ID.
        if(SUCCEEDED(set(PKEY_AppUserModel_RelaunchCommand,(L"\""+path+L"\"").c_str()))&&
           SUCCEEDED(set(PKEY_AppUserModel_RelaunchDisplayNameResource,(L"@"+path+L",-"+std::to_wstring(IDS_SORI_NAME)).c_str()))&&
           SUCCEEDED(set(PKEY_AppUserModel_RelaunchIconResource,(path+L",-"+std::to_wstring(IDI_SORI)).c_str()))&&
           SUCCEEDED(set(PKEY_AppUserModel_ID,appUserModelId))) return;
    }
    // Free window properties on destruction or after a partial write.
    set(PKEY_AppUserModel_ID,nullptr);
    set(PKEY_AppUserModel_RelaunchCommand,nullptr);
    set(PKEY_AppUserModel_RelaunchDisplayNameResource,nullptr);
    set(PKEY_AppUserModel_RelaunchIconResource,nullptr);
}
}
