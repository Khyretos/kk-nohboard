#pragma once
#include "windows.h"

using REFKNOWNFOLDERID = const wchar_t*;
inline const wchar_t* const FOLDERID_LocalAppData = L"/Users/Kim/AppData/Local";
inline const wchar_t* const FOLDERID_RoamingAppData = L"/Users/Kim/AppData/Roaming";
inline const wchar_t* const FOLDERID_Fonts = L"/Windows/Fonts";
#define SUCCEEDED(r) ((r) >= 0)

inline HRESULT SHGetKnownFolderPath(REFKNOWNFOLDERID id, int, void*, PWSTR* out) {
    std::wstring s = id;
    *out = static_cast<PWSTR>(std::calloc(s.size() + 1, sizeof(wchar_t)));
    s.copy(*out, s.size());
    return 0;
}
inline void CoTaskMemFree(void* p) { std::free(p); }
