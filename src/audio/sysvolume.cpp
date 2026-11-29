// SPDX-License-Identifier: Apache-2.0
//
// sysvolume.cpp -- 系统播放音量 + 默认输出设备切换。

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "sysvolume.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>

#include <array>
#include <cstdio>
#include <vector>

#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

namespace fxchain {
namespace {

// endpointId：null / 空 = 系统默认端点（原行为）；非空 = 按
// IMMDevice::GetId 的端点 id 打开。
//
// ★ 被拔掉但仍在注册表里的端点这里**照样取得到**（DEVICE_STATE_NOT_ACTIVE）。
//   对「取消静音」这恰好是对的：被拔端点的静音状态仍可改，插回来时
//   不会莫名静着。
ComPtr<IAudioEndpointVolume> getEndpointVolume(const wchar_t* endpointId = nullptr) {
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return nullptr;

    ComPtr<IMMDevice> dev;
    if (endpointId && endpointId[0]) {
        if (FAILED(en->GetDevice(endpointId, &dev))) return nullptr;
    } else {
        if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) return nullptr;
    }

    ComPtr<IAudioEndpointVolume> vol;
    if (FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                             &vol))) return nullptr;
    return vol;
}

std::string wideToUtf8(const wchar_t* w) {
    if (!w) return {};
    char b[512] = {};
    WideCharToMultiByte(CP_UTF8, 0, w, -1, b, 511, nullptr, nullptr);
    return b;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int need = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (need <= 1) return {};
    std::wstring w(static_cast<size_t>(need - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), need);
    return w;
}

// ---- 未公开的 IPolicyConfigVista（切默认设备用，Windows Vista+ 一直可用）----
//
// 注意：这里必须用 IPolicyConfigVista 的方法顺序，它和 IPolicyConfig 不一样 ——
// IPolicyConfigVista 没有 ResetDeviceFormat，所以从 SetDeviceFormat 往后整体前移一格。
// 若照抄 IPolicyConfig 的顺序（多一个 ResetDeviceFormat）来调 Vista 接口，
// SetDefaultEndpoint 会落到 SetEndpointVisibility 的槽位上，调用直接失败。
//
// 这些 IID/CLSID/方法顺序都属于逆向 Windows 得到的接口定义（同一事实有多个独立来源），
// 不是从某个具体项目拷贝的代码，因此与项目的 Apache-2.0 许可证兼容。
struct DECLSPEC_UUID("568b9108-44bf-40b4-9006-86afe5b5a620") IPolicyConfigVista : IUnknown {
    virtual HRESULT GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT SetDefaultEndpoint(PCWSTR wszDeviceId, ERole eRole) = 0;
    virtual HRESULT SetEndpointVisibility(PCWSTR, INT) = 0;
};

// 老版 IPolicyConfig（有 ResetDeviceFormat），只在老 CLSID 上才用。
struct DECLSPEC_UUID("f8679f50-850a-41cf-9c72-430f290290c8") IPolicyConfig : IUnknown {
    virtual HRESULT GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT SetDefaultEndpoint(PCWSTR wszDeviceId, ERole eRole) = 0;
    virtual HRESULT SetEndpointVisibility(PCWSTR, INT) = 0;
};

// CLSID 与其配套的 IID 是成对的，不能混搭：
//   CPolicyConfigClient      {870af99c-d171-4d9e-af0d-f62bf91b685d} -> IPolicyConfig      (f8679f50)
//   CPolicyConfigVistaClient {294935ce-f637-4e7c-a41b-ab255460b862} -> IPolicyConfigVista (568b9108)
// Win11 上老 CLSID 未注册（REGDB_E_CLASSNOTREG），只能走 Vista 这一对；
// 老 CLSID 保留作 Vista 之前系统的回退。
const CLSID CLSID_PolicyConfigClient =
    {0x870af99c, 0xd171, 0x4d9e, {0xaf, 0x0d, 0xf6, 0x2b, 0xf9, 0x1b, 0x68, 0x5d}};
const CLSID CLSID_PolicyConfigVistaClient =
    {0x294935CE, 0xF637, 0x4E7C, {0xA4, 0x1B, 0xAB, 0x25, 0x54, 0x60, 0xB8, 0x62}};

// 把某个角色设成 targetId。
// 优先用 Win11 注册的 Vista 版；失败再退回老版 IPolicyConfig。
bool callSetDefaultEndpoint(PCWSTR targetId, ERole role) {
    {
        ComPtr<IPolicyConfigVista> pc;
        HRESULT hr = CoCreateInstance(CLSID_PolicyConfigVistaClient, nullptr, CLSCTX_ALL,
                                      __uuidof(IPolicyConfigVista),
                                      reinterpret_cast<void**>(pc.GetAddressOf()));
        if (SUCCEEDED(hr) && pc)
            return SUCCEEDED(pc->SetDefaultEndpoint(targetId, role));
    }
    {
        ComPtr<IPolicyConfig> pc;
        HRESULT hr = CoCreateInstance(CLSID_PolicyConfigClient, nullptr, CLSCTX_ALL,
                                      __uuidof(IPolicyConfig),
                                      reinterpret_cast<void**>(pc.GetAddressOf()));
        if (SUCCEEDED(hr) && pc)
            return SUCCEEDED(pc->SetDefaultEndpoint(targetId, role));
    }
    return false;
}

// 复核：该角色当前默认设备是不是 targetId。
bool isRoleDefault(const std::wstring& targetId, ERole role) {
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return false;

    ComPtr<IMMDevice> dev;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, role, &dev))) return false;

    LPWSTR id = nullptr;
    if (FAILED(dev->GetId(&id)) || !id) return false;
    bool same = (targetId == id);
    CoTaskMemFree(id);
    return same;
}

} // namespace

float getSystemVolume() {
    auto vol = getEndpointVolume();
    if (!vol) return -1.0f;
    float v = 0;
    if (FAILED(vol->GetMasterVolumeLevelScalar(&v))) return -1.0f;
    return v;
}

bool setSystemVolume(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    auto vol = getEndpointVolume();
    if (!vol) return false;
    return SUCCEEDED(vol->SetMasterVolumeLevelScalar(v, nullptr));
}

bool isSystemMuted() {
    auto vol = getEndpointVolume();
    if (!vol) return false;
    BOOL m = FALSE;
    if (FAILED(vol->GetMute(&m))) return false;
    return m != FALSE;
}

bool setSystemMuted(bool muted) {
    auto vol = getEndpointVolume();
    if (!vol) return false;
    return SUCCEEDED(vol->SetMute(muted ? TRUE : FALSE, nullptr));
}

std::string defaultRenderEndpointId() {
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return {};
    ComPtr<IMMDevice> dev;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) return {};
    LPWSTR id = nullptr;
    if (FAILED(dev->GetId(&id)) || !id) return {};
    std::string out = wideToUtf8(id);
    CoTaskMemFree(id);
    return out;
}

// 切换前快照三个角色的默认端点，失败时才能把半完成的事务恢复干净。
std::wstring defaultRenderEndpointIdForRole(ERole role) {
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return {};
    ComPtr<IMMDevice> dev;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, role, &dev))) return {};
    LPWSTR id = nullptr;
    if (FAILED(dev->GetId(&id)) || !id) return {};
    std::wstring out(id);
    CoTaskMemFree(id);
    return out;
}

// ★ 按**端点 id**静音/取消静音 —— 静音时记下 id、恢复时按 id 找回。
//
//   setSystemMuted 系列操作的都是「取的那一刻的默认端点」：会话中途
//   用户换了默认设备（或拔掉设备触发自动迁移）的话，断开时的「默认」
//   已经不是静音时的那个 —— 恢复会打在别的端点上：原来那个永久静着，
//   新默认上用户自己设的静音反而被打开。按 id 找回就没有这个错位。
//   （2026-10-24 二次全面复审 N3）
//
//   返回值的三种情况：
//     · id 为空          → 退回 setSystemMuted（旧行为，兼容旧配置）
//     · 指定端点不存在   → 返回 **true**（视为成功）：端点都没了，它上面
//                          的静音状态也随之作废，没什么可恢复的；绝不去碰
//                          「当时的新默认」—— 用户可能自己把它静着。
//     · SetMute 真失败   → false，调用方按既有约定保留标记重试
bool setSystemMutedOn(bool muted, const std::string& endpointIdUtf8) {
    if (endpointIdUtf8.empty()) return setSystemMuted(muted);
    const std::wstring w = utf8ToWide(endpointIdUtf8);
    if (w.empty()) return setSystemMuted(muted);   // 转换失败（id 实为 ASCII，理论不到这）
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return false;
    ComPtr<IMMDevice> dev;
    const HRESULT hrGet = en->GetDevice(w.c_str(), &dev);
    if (FAILED(hrGet)) {
        // 只有明确“端点不存在”才能视为恢复成功；COM/RPC/驱动瞬时失败
        // 必须返回 false，让调用方保留静音恢复标记并稍后重试。
        return hrGet == E_NOTFOUND || hrGet == HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    if (!dev) return false;
    ComPtr<IAudioEndpointVolume> vol;
    if (FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                             &vol))) return false;
    return SUCCEEDED(vol->SetMute(muted ? TRUE : FALSE, nullptr));
}

// ---- 默认设备切换 ----

std::string getDefaultRenderDeviceName() {
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return {};

    ComPtr<IMMDevice> dev;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) return {};

    ComPtr<IPropertyStore> ps;
    if (FAILED(dev->OpenPropertyStore(STGM_READ, &ps))) return {};

    PROPVARIANT pv;
    PropVariantInit(&pv);
    std::string out;
    if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
        out = wideToUtf8(pv.pwszVal);
    PropVariantClear(&pv);
    return out;
}

std::vector<std::pair<std::string, std::string>> listRenderDevicesWithId() {
    std::vector<std::pair<std::string, std::string>> out;

    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return out;

    ComPtr<IMMDeviceCollection> coll;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll))) return out;

    UINT32 n = 0;
    coll->GetCount(&n);
    for (UINT32 i = 0; i < n; ++i) {
        ComPtr<IMMDevice> d;
        if (FAILED(coll->Item(i, &d))) continue;

        std::string id, name;
        LPWSTR wid = nullptr;
        if (SUCCEEDED(d->GetId(&wid)) && wid) {
            id = wideToUtf8(wid);
            CoTaskMemFree(wid);
        }
        ComPtr<IPropertyStore> ps;
        if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps))) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &pv)) &&
                pv.vt == VT_LPWSTR)
                name = wideToUtf8(pv.pwszVal);
            PropVariantClear(&pv);
        }
        if (!id.empty()) out.emplace_back(id, name);
    }
    return out;
}

std::vector<std::string> listRenderDevices() {
    std::vector<std::string> out;

    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return out;

    ComPtr<IMMDeviceCollection> coll;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll))) return out;

    UINT32 n = 0;
    coll->GetCount(&n);
    for (UINT32 i = 0; i < n; ++i) {
        ComPtr<IMMDevice> d;
        if (FAILED(coll->Item(i, &d))) continue;
        ComPtr<IPropertyStore> ps;
        if (FAILED(d->OpenPropertyStore(STGM_READ, &ps))) continue;
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
            out.push_back(wideToUtf8(pv.pwszVal));
        PropVariantClear(&pv);
    }
    return out;
}

bool setDefaultRenderDevice(const std::string& nameSubstring,
                            bool* rollbackFailed) {
    if (rollbackFailed) *rollbackFailed = false;
    if (nameSubstring.empty()) return false;

    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return false;

    ComPtr<IMMDeviceCollection> coll;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll))) return false;

    UINT32 n = 0;
    coll->GetCount(&n);

    std::wstring targetId;
    std::wstring fallbackId;   // 唯一的子串匹配项（保留旧行为作回退）
    size_t partialMatches = 0;
    for (UINT32 i = 0; i < n; ++i) {
        ComPtr<IMMDevice> d;
        if (FAILED(coll->Item(i, &d))) continue;

        ComPtr<IPropertyStore> ps;
        if (FAILED(d->OpenPropertyStore(STGM_READ, &ps))) continue;
        PROPVARIANT pv;
        PropVariantInit(&pv);
        std::string nm;
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
            nm = wideToUtf8(pv.pwszVal);
        PropVariantClear(&pv);

        if (nm.empty()) continue;
        const bool exact = (nm == nameSubstring);
        const bool partial = nm.find(nameSubstring) != std::string::npos;
        if (!exact && !partial) continue;

        LPWSTR id = nullptr;
        if (SUCCEEDED(d->GetId(&id)) && id) {
            if (exact) {
                targetId = id;
                CoTaskMemFree(id);
                break;                 // ★ 精确匹配优先，不受枚举顺序影响
            }
            if (fallbackId.empty()) fallbackId = id;
            ++partialMatches;
            CoTaskMemFree(id);
        }
    }

    if (targetId.empty()) {
        // 没有精确匹配时，只在子串候选唯一才回退。多个相似名字（例如
        // CABLE Input / CABLE Input (Legacy)）继续选第一个会把用户切错设备。
        if (partialMatches != 1) return false;
        targetId = fallbackId;
    }
    if (targetId.empty()) return false;

    // 按 nameSubstring 找到目标设备后，用 IPolicyConfig 系列接口把它设成默认。
    // 三个角色必须当事务处理：切换前保存原端点，任一复核失败都恢复，
    // 否则 eMultimedia/eCommunications 可能已经切走而 eConsole 失败，
    // 调用方却以为“完全没切”，本机输出会留在无人采集的虚拟端点。
    std::array<std::wstring, 3> original{};
    std::array<bool, 3> canSet{};
    for (int role = 0; role <= 2; ++role) {
        original[role] = defaultRenderEndpointIdForRole(static_cast<ERole>(role));
        canSet[role] = !original[role].empty();
    }
    if (!canSet[0]) return false;   // eConsole 无快照就不动手，避免半事务

    auto restoreRole = [&](int role) {
        if (!canSet[role]) return true;   // 没有快照的角色从未被本事务修改
        const ERole r = static_cast<ERole>(role);
        // 目标设置全部失败时，原角色通常根本没动过。先确认已恢复，
        // 不能因同一个故障导致重设原值也失败就误报 rollbackFailed。
        if (isRoleDefault(original[role], r)) return true;
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (callSetDefaultEndpoint(original[role].c_str(), r) &&
                isRoleDefault(original[role], r)) {
                return true;
            }
            Sleep(50);
        }
        return false;
    };
    auto restoreAll = [&]() {
        bool all = restoreRole(0);
        all = restoreRole(1) && all;
        all = restoreRole(2) && all;
        if (rollbackFailed) *rollbackFailed = !all;
    };

    bool anyOk = false;
    for (int role = 0; role <= 2; ++role) {
        if (!canSet[role]) continue;
        const ERole r = static_cast<ERole>(role);
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (callSetDefaultEndpoint(targetId.c_str(), r)) { anyOk = true; break; }
            Sleep(80);
        }
    }
    if (!anyOk) {
        restoreAll();
        return false;
    }

    // 复核：用独立 enumerator 读回来，确认真的切过去了。
    // 有些驱动/USB 声卡切换是异步的，给一点时间。
    //
    // ★ 判据：eConsole 必须成功；eMultimedia / eCommunications 不阻止成功。
    //   历史上三个 role 全查（2026-10-18 审查 P2-5），但部分驱动本来就不让
    //   eCommunications 跟随 —— 那种机器上每次连接都判切换失败、恢复标记
    //   永不清、每次启动都重试一次恢复。因此这里只复核实际决定系统默认输出的
    //   eConsole；另外两个角色仍会尝试设置，但不作为成功前提。
    //   （2026-11-28 外部审查 P2-13）
    for (int i = 0; i < 10; ++i) {
        if (isRoleDefault(targetId, eConsole)) return true;
        // 前几次可能只是异步还没生效，继续等；最后一次就别等了。
        if (i < 9) Sleep(50);
    }
    // eConsole 一直没切过去：恢复快照；若恢复也失败，明确告知调用方保留标记。
    restoreAll();
    return false;
}

} // namespace fxchain
