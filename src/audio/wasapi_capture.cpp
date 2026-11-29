// SPDX-License-Identifier: Apache-2.0
//
// wasapi_capture.cpp -- WASAPI 环回采集实现（多设备混音）。
//
// AllDevices 模式：枚举所有输出设备，每台开一个环回采集 + 一个采集线程。
// 每台设备的数据进自己的队列，主循环按帧取出、相加、输出。
//
// 关键设计：
//   - 取"各队列里最大的帧数"，不是最小值。取最小值的话，只要有一台设备
//     当前没在渲染音频（虚拟声卡、没插耳机的口），它的队列永远空，
//     最小值恒为 0，整条链路就一个采样都发不出去。
//   - 数据不够的设备补静音，保证多设备时间轴对齐。

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "wasapi_capture.h"
#include "capture_queue.h"
#include "drain_gate.h"

#include <windows.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

namespace fxchain {
namespace {

// 任意格式 -> float（-1.0 .. 1.0）
inline float toFloat(const BYTE* p, const WAVEFORMATEX* fmt, UINT32 frame, UINT32 ch) {
    const UINT32 channels = fmt->nChannels;
    const UINT32 idx      = frame * channels + ch;
    switch (fmt->wBitsPerSample) {
        case 16: {
            int16_t v;
            std::memcpy(&v, p + idx * 2, 2);
            return v / 32768.0f;
        }
        case 24: {
            // 24-bit 小端。必须在无符号域组装再转有符号 ——
            // 直接 (q[2] << 24) 会溢出 INT_MAX，是有符号左移 UB。
            const BYTE* q = p + idx * 3;
            const uint32_t u = (uint32_t(q[0]) << 8)
                             | (uint32_t(q[1]) << 16)
                             | (uint32_t(q[2]) << 24);
            const int32_t v = static_cast<int32_t>(u);
            return (v >> 8) / 8388608.0f;
        }
        case 32: {
            bool isFloat = (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
            if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
                auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
                isFloat = (ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
            }
            if (isFloat) {
                float v;
                std::memcpy(&v, p + idx * 4, 4);
                return v;
            }
            int32_t v;
            std::memcpy(&v, p + idx * 4, 4);
            return v / 2147483648.0f;
        }
        default:
            return 0.0f;
    }
}

inline int16_t clampS16(float v) {
    if (v > 1.0f)  v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    return static_cast<int16_t>(std::lround(v * 32767.0f));
}

std::string wideToUtf8(const wchar_t* w) {
    if (!w) return {};
    char buf[512] = {};
    WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, sizeof(buf) - 1, nullptr, nullptr);
    return buf;
}

// （这里原来有个 appDataDir()，只为写 level.txt 打点用 ——
//   打点删掉后它没有调用点了，而且带 CreateDirectoryA 副作用。
//   2026-10-18 连同打点一起清掉。）

// ---- 单台设备的采集 ----
struct DeviceCapture {
    ComPtr<IMMDevice>           device;
    ComPtr<IAudioClient>        client;
    ComPtr<IAudioCaptureClient> capture;
    WAVEFORMATEX* mixFormat = nullptr;
    HANDLE        event     = nullptr;
    std::string   name;
            std::atomic<bool> running{false};
        DrainGate      drainGate;         // discard 后先排空 WASAPI 自身缓冲
        std::atomic<long> lastError_{0};   // 最近一次运行中失败的 HRESULT（0 = 正常）
        std::atomic<int>  failures{0};     // 运行中失败次数（供上层判断）

    // 诊断统计
    std::atomic<uint64_t> pulled{0};
    std::atomic<uint64_t> starved{0};

    ~DeviceCapture() {
        if (mixFormat) CoTaskMemFree(mixFormat);
        if (event)     CloseHandle(event);
    }

    bool open(const ComPtr<IMMDevice>& dev, std::string& err) {
        device = dev;

        ComPtr<IPropertyStore> props;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
                name = wideToUtf8(pv.pwszVal);
            PropVariantClear(&pv);
        }

        HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
        if (FAILED(hr)) { err = "Activate failed"; return false; }

        hr = client->GetMixFormat(&mixFormat);
        if (FAILED(hr)) { err = "GetMixFormat failed"; return false; }

        const REFERENCE_TIME dur = 30 * 10000;   // 30ms
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                AUDCLNT_STREAMFLAGS_LOOPBACK |
                                    AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                dur, 0, mixFormat, nullptr);
        if (FAILED(hr)) { err = "Initialize(loopback) failed"; return false; }

        event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event) { err = "CreateEvent failed"; return false; }

        hr = client->SetEventHandle(event);
        if (FAILED(hr)) { err = "SetEventHandle failed"; return false; }

        hr = client->GetService(IID_PPV_ARGS(&capture));
        if (FAILED(hr)) { err = "GetService failed"; return false; }

        return true;
    }

    // 把设备当前所有可读的数据抽干，转成交错立体声 s16
    UINT32 pull(std::vector<int16_t>& out) {
        if (!capture || !mixFormat) return 0;

        out.clear();
        lastError_.store(0);
        UINT32 total = 0;

        for (;;) {
            BYTE*  data   = nullptr;
            UINT32 frames = 0;
            DWORD  flags  = 0;

            HRESULT hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) {
                // ★ 运行中失效（USB 声卡拔出、端点被禁用、驱动重置）——
                //   原来和「本轮没数据」一样只 break，采集线程就静静地停在
                //   那里，界面还显示「已连接」，用户听到的是「突然没声音」，
                //   而且永远不重连。（2026-10-19 第五轮复核 P2-A）
                //
                //   这里记下来：上层 pull() 会把 lastError_ 暴露出去，
                //   Session::pump() 看到就断开重连。
                lastError_ = hr;
                if (hr == AUDCLNT_E_DEVICE_INVALIDATED ||
                    hr == AUDCLNT_E_RESOURCES_INVALIDATED) {
                    // 设备彻底没了：让本设备的循环退出，别每 200ms 空转
                    running.store(false);
                }
                break;
            }
            if (frames == 0) break;   // 正常：这轮确实没数据

            const size_t base = out.size();
            out.resize(base + frames * 2);

            int16_t* dst = out.data() + base;

            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                std::memset(dst, 0, frames * 2 * sizeof(int16_t));
            } else {
                const UINT32 srcCh = mixFormat->nChannels;
                for (UINT32 f = 0; f < frames; ++f) {
                    float l, r;
                    if (srcCh == 1) {
                        l = r = toFloat(data, mixFormat, f, 0);
                    } else if (srcCh == 2) {
                        l = toFloat(data, mixFormat, f, 0);
                        r = toFloat(data, mixFormat, f, 1);
                    } else {
                        l = toFloat(data, mixFormat, f, 0);
                        r = toFloat(data, mixFormat, f, 1);
                        for (UINT32 c = 2; c < srcCh; ++c) {
                            float v = toFloat(data, mixFormat, f, c) * 0.5f;
                            l += v;
                            r += v;
                        }
                        l *= 0.7f;
                        r *= 0.7f;
                    }
                    dst[f * 2 + 0] = clampS16(l);
                    dst[f * 2 + 1] = clampS16(r);
                }
            }

            capture->ReleaseBuffer(frames);
            total += frames;
        }
        return total;
    }
};

} // namespace

// ============================================================
struct WasapiCapture::Impl {
    ComPtr<IMMDeviceEnumerator> enumerator;
    std::vector<std::unique_ptr<DeviceCapture>> devices;
    std::vector<std::unique_ptr<CaptureQueue>> queues;
    uint32_t rate = 44100;
    // audioEpoch 只在 mute discard 时推进：旧 pull 跨 discard 后整块丢弃。
    // peakEpoch 在 mute discard 与健康 exchange 时推进：旧音频仍可播放，
    // 但不再计入新峰值窗口/静音计时。run 不跨 peakEpoch 混音。
    std::mutex epochMutex;
    std::atomic<uint64_t> audioEpoch{0};
    std::atomic<uint64_t> peakEpoch{0};
};

WasapiCapture::WasapiCapture(WasapiCaptureConfig cfg) : cfg_(cfg) {
    impl_ = std::make_unique<Impl>();
}

WasapiCapture::~WasapiCapture() {
    stop();
}

std::vector<std::string> WasapiCapture::listRenderDevices() {
    std::vector<std::string> out;
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en)))) return out;

    ComPtr<IMMDeviceCollection> coll;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll))) return out;

    UINT32 n = 0;
    coll->GetCount(&n);
    for (UINT32 i = 0; i < n; ++i) {
        ComPtr<IMMDevice> dev;
        if (FAILED(coll->Item(i, &dev))) continue;
        ComPtr<IPropertyStore> props;
        if (FAILED(dev->OpenPropertyStore(STGM_READ, &props))) continue;
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
            out.push_back(wideToUtf8(pv.pwszVal));
        PropVariantClear(&pv);
    }
    return out;
}

bool WasapiCapture::open(std::string* errOut) {
    auto fail = [&](const char* m) { if (errOut) *errOut = m; return false; };

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&impl_->enumerator));
    if (FAILED(hr)) return fail("CoCreateInstance(MMDeviceEnumerator) failed");

    // ★ open() 幂等 + 契约收紧。
    //
    //   下面两个容器是**追加式**的：同一对象二次 open 会把同一端点再采
    //   一路、样本直接相加 —— 音量翻倍、限幅失真。当前全部调用方都是
    //   新对象只 open 一次；这里给未来的调用方封死这颗地雷。
    //   但清空有前提：采集 worker 持有 devices[i] 的裸指针，**跑着的时候
    //   清就是悬垂** —— 所以 open() 只服务「没在跑」的对象（要先 stop()
    //   并等 worker 退出，join 由调用方负责，与 run() 的契约一致）。
    //   顺带清掉上一轮可能残留的停止意图（见 RunGate）。
    //   （2026-10-24 二次全面复审 R1/R2）
    if (runGate_.isRunning()) {
        return fail("open() while capture is running");
    }
    if (!impl_->devices.empty()) {
        impl_->devices.clear();
        impl_->queues.clear();
    }
    runGate_.reset();

    std::vector<ComPtr<IMMDevice>> targets;
    // 配置端点打不开时允许回退系统默认（DefaultOnly 且真用上了配置端点）。
    bool configuredFallback = false;

    // 目前固定走单设备模式（默认输出设备）。
    //
    // 多设备混音（AllDevices）的实现保留在下面，但它实测有未解决的问题：
    // 多台设备同时打开时采集到的全是静音，单设备则正常。怀疑是各设备
    // 时钟/缓冲不同步导致的，没查清楚。接管模式下这个功能也用不上
    // （声音都进虚拟声卡了，采一台就够），所以暂不启用。
    if (cfg_.mode == CaptureMode::DefaultOnly) {
        ComPtr<IMMDevice> dev;
        // 用户指定了某个输出端点就用它；没指定（或那个设备已经不在了）
        // 就用系统默认。**回退而不是报错** —— 设备被拔掉、改名、
        // 或者用户换了台机器，都不该让整个程序采集不了。
        if (!cfg_.deviceId.empty()) {
            impl_->enumerator->GetDevice(cfg_.deviceId.c_str(), &dev);

            // ★ 光看 GetDevice() 成功不够。被拔掉/停用的端点**仍留在注册表
            //   里**，GetDevice 会照常返回一个 DEVICE_STATE_NOT_ACTIVE 的
            //   对象 —— 于是回退分支被跳过，Activate/Initialize 才失败，
            //   open() 整体报错。表现是「拔了 USB 声卡，每次连接都启动失败，
            //   只能在菜单里手动重选」。
            //   这里主动查一次状态，非 ACTIVE 就当作取不到，走回退。
            if (dev) {
                DWORD st = 0;
                if (FAILED(dev->GetState(&st)) || st != DEVICE_STATE_ACTIVE) {
                    dev.Reset();
                }
            }
            // 真取到了配置端点：它要是下面打不开（独占占用 / 驱动卡死），
            // 还有一次回退默认的机会（见打开循环里的 configuredFallback）。
            configuredFallback = (dev != nullptr);
        }
        if (!dev) {
            if (FAILED(impl_->enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &dev)))
                return fail("no default playback device");
        }
        targets.push_back(dev);
    } else {
        ComPtr<IMMDeviceCollection> coll;
        if (FAILED(impl_->enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll)))
            return fail("EnumAudioEndpoints failed");
        UINT32 n = 0;
        coll->GetCount(&n);
        for (UINT32 i = 0; i < n; ++i) {
            ComPtr<IMMDevice> dev;
            if (SUCCEEDED(coll->Item(i, &dev))) targets.push_back(dev);
        }
        if (targets.empty()) return fail("no active playback device");
    }

    // 逐台打开；打不开的跳过（一台失败不该让整个功能失效）
    for (auto& dev : targets) {
        auto dc = std::make_unique<DeviceCapture>();
        std::string err;
        if (dc->open(dev, err)) {
            impl_->devices.push_back(std::move(dc));
            continue;
        }
        // ★ 配置端点状态是 ACTIVE、真打开却失败（被独占模式占用 /
        //   AUDCLNT_E_DEVICE_IN_USE、驱动卡死）→ 回退系统默认再试一次。
        //   上面的 GetState 检查只能挡「已拔/已禁用」，这一类要真打开
        //   才知道。头文件承诺「拔掉、改名、换机器都不该让整个程序
        //   采集不了」—— 这一支原来没兑现：每次重连弹「启动失败」，
        //   用户只能手动重选设备。默认端点也打不开才真正失败
        //   （由下面判空统一报错，错误信息仍然准确）。
        //   （2026-10-24 二次全面复审 N2）
        if (!configuredFallback) continue;
        ComPtr<IMMDevice> def;
        if (FAILED(impl_->enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &def)))
            continue;
        auto dc2 = std::make_unique<DeviceCapture>();
        std::string err2;
        if (dc2->open(def, err2)) {
            impl_->devices.push_back(std::move(dc2));
            // 回退成功也要留下「为什么回退」—— 用户报「音源不对」时，
            // 没有这条就只能靠猜（P3-1）。
            if (errOut) {
                *errOut += "配置的采集端点打开失败（" + err +
                           "），已回退到系统默认设备；";
            }
        }
    }

    if (impl_->devices.empty()) return fail("no playback device could be opened");

    impl_->rate = impl_->devices[0]->mixFormat->nSamplesPerSec;
    for (size_t i = 0; i < impl_->devices.size(); ++i)
        impl_->queues.push_back(std::make_unique<CaptureQueue>());

    return true;
}

size_t WasapiCapture::deviceCount() const {
    return impl_ ? impl_->devices.size() : 0;
}

std::vector<std::string> WasapiCapture::deviceNames() const {
    std::vector<std::string> out;
    if (!impl_) return out;
    for (auto& d : impl_->devices) out.push_back(d->name);
    return out;
}

uint32_t WasapiCapture::deviceSampleRate() const {
    return impl_ ? impl_->rate : 44100;
}

uint32_t WasapiCapture::deviceChannels() const { return 2; }

void WasapiCapture::run(const AudioChunkCallback& cb,
                        const AudioChunkTokenSource& tokenSource) {
    if (!impl_ || impl_->devices.empty()) return;

    // ★ 用 CAS 原子声明 Run：stop() 先到时状态已是 StopRequested，
    //   tryStart 必失败；tryStart 先成功后 stop() 立即使所有循环退出。
    //   不再使用 check -> store(true) 的两段写法，消除 stop 恰好落在
    //   两者之间时把停止意图覆盖、导致 producer.join() 永久等待的竞态。
    if (!runGate_.tryStart()) {
        // 上一轮还在跑，或停止请求先于 run() 到达 —— 都不启动。
        // 想再跑就重新 open()（它会 reset 状态机）。
        return;
    }

    // ---- 每台设备一个采集线程 ----
    startFailures_.store(0);   // 每次开始采集都从 0 算
    runtimeFailures_.store(0);
    std::vector<std::thread> workers;
    workers.reserve(impl_->devices.size());

    for (size_t i = 0; i < impl_->devices.size(); ++i) {
        workers.emplace_back([this, i]() {
            // ★ 这个线程要直接用 COM 接口（IAudioClient / IAudioCaptureClient）。
            //   不初始化就调，在当前实践里能跑（WASAPI 的共享模式对象是
            //   进程内自由线程的），但那是**未承诺的行为** —— 一旦某个
            //   驱动把它们标成单元线程，就会拿到 RPC_E_WRONG_THREAD。
            //   每个线程一行 CoInitializeEx/MTA 是标准动作，成本为零。
            //   （2026-10-23 外部审查 P3，2026-10-24 补）
            //
            //   用 MTA（COINIT_MULTITHREADED）：这些接口不碰 UI，
            //   多线程单元省掉消息泵，正好适合采集线程。
            const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const bool comOk = SUCCEEDED(hrCom);
            // S_FALSE = 本线程已经初始化过；那种情况**不该**由我们再
            // CoUninitialize（会少减一次引用计数）。用 RAII 保证各条
            // return 路径都还原，不靠每处手写。
            const bool comOwned = (hrCom == S_OK);

            // 这个 lambda 有 3 条提前 return，手写 CoUninitialize 必漏。
            struct ComGuard {
                bool owned;
                ~ComGuard() { if (owned) CoUninitialize(); }
            } comGuard{comOwned};

            // ★ 采集 worker 挂进 MMCSS「Pro Audio」调度类。
            //   timeBeginPeriod 只保证按时醒；CPU 被编译/游戏/导出占满时，
            //   醒了也未必抢得到时间片 —— GetBuffer 搬运不能被饿，饿的
            //   是整段丢音（不是爆音，是缺块）。同样用 RAII：与 ComGuard
            //   同理，提前 return 的路径不能漏撤销。
            //   失败（返回 0）只是拿不到提升，不影响采集。
            //   （2026-10-24 对比 WinAirCast 后补）
            DWORD mmcssTask = 0;   // 官方要求：首次调用必须传 0
            struct MmcssGuard {
                HANDLE h;
                ~MmcssGuard() { if (h) AvRevertMmThreadCharacteristics(h); }
            } mmcss{AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcssTask)};

            DeviceCapture* dc = impl_->devices[i].get();
            CaptureQueue*  q  = impl_->queues[i].get();
            std::vector<int16_t> local;

            if (!comOk) {
                // 初始化失败就没法用这些接口，按「启动失败」上报，
                // 让上层走重连，而不是在这里静默退化成"采不到数据"。
                startFailures_.fetch_add(1);
                return;
            }

            HRESULT hr = dc->client->Start();
            if (FAILED(hr)) {
                // ★ 不能只是 return —— 那会让上层以为「还在跑」：
                //   状态机仍是 Running、界面显示已连接、却一个采样都收不到。
                //   记下失败数，上层读 startFailures()/runtimeFailures() 后走重连
                //   （2026-10-18 第四轮外部审查 P2-1）。
                startFailures_.fetch_add(1);
                return;
            }
            dc->running.store(true);

            while (runGate_.isRunning() && dc->running.load()) {
                // ★ 等 200ms,无论事件到没到都往下拉一次 —— 不能超时就 continue。
                //   设备失效（AUDCLNT_E_DEVICE_INVALIDATED）只能从 GetBuffer 拿到，
                //   而 MSDN 不保证失效时引擎一定补发一次事件：只等事件的话，
                //   失效后这个线程每 200ms 空转，lastError_ 永远是 0，
                //   runtimeFailures 不涨，看门狗看不见 ——「已连接但无声」
                //   要一直拖到接收端 RTP 超时才被兜底。
                //   正常无数据时 pull 返回 0 帧，开销可忽略；这里把
                //   「事件 + 轮询」的混合模式做实（文件头本就自称 hybrid）。
                //   （2026-10-24 二次全面复审 N1）
                WaitForSingleObject(dc->event, 200);

                uint64_t pullAudioEpoch = 0;
                uint64_t pullPeakEpoch = 0;
                bool draining = false;
                {
                    // 与 discard 请求 drain 的临界区一致，避免读到新 audioEpoch
                    // 却还没看到 drain 标记。
                    std::lock_guard<std::mutex> epochLk(impl_->epochMutex);
                    pullAudioEpoch = impl_->audioEpoch.load(std::memory_order_relaxed);
                    pullPeakEpoch = impl_->peakEpoch.load(std::memory_order_relaxed);
                    draining = dc->drainGate.needsDrain();
                }
                UINT32 got = dc->pull(local);
                if (draining) {
                    if (got > 0 || dc->lastError_.load() == 0)
                        dc->drainGate.markDrained(pullAudioEpoch);
                    if (got > 0) continue;   // 整块丢弃，清掉 WASAPI 旧缓冲
                }
                if (got == 0) {
                    // ★ pull 失败（不只是「没数据」）要往上抛，否则设备在
                    //   运行中失效后这个线程就静静空转，上层永远不知道 ——
                    //   界面一直「已连接」，用户听到的是突然没声音。
                    //   （2026-10-19 第五轮复核 P2-A）
                    const long err = dc->lastError_.load();
                    if (err != 0) {
                        ++dc->failures;
                        // 运行中失效 —— 记到另一个计数器，
                        // 上层据此给出「播放中设备失效」而不是「启动失败」
                        runtimeFailures_.fetch_add(1);
                        // 退出前显式停流：client->Release() 虽然隐式会停，
                        // 但显式 Stop 让「线程退出 = 流已停」不变量成立（P3-3）。
                        if (dc->client) dc->client->Stop();
                        // ★ 同步清 running：pull() 只在设备失效的两个错误码上
                        //   会自己清，其他错误码不经那条路，不清就留下
                        //   「线程已退、running 还是 true」的自相矛盾状态。
                        //   （2026-11-28 外部审查 P2-5）
                        dc->running.store(false);
                        return;                        // 本设备线程退出，别空转
                    }
                    ++dc->starved;
                    continue;
                }
                dc->pulled += got;

                // 写进自己的队列；满了丢最老的（实时优先，绝不阻塞采集）。
                // pull 前若仍是旧 audioEpoch，discard 可能发生在 pull 期间：
                // 入队锁内再次复核，旧块整块丢弃。peakEpoch 随块保存，健康
                // exchange 只让旧块退出峰值统计，不丢可播放音频。
                {
                    std::lock_guard<std::mutex> epochLk(impl_->epochMutex);
                    if (pullAudioEpoch != impl_->audioEpoch.load(std::memory_order_relaxed))
                        continue;
                    q->append(pullPeakEpoch, local);
                }
            }

            dc->client->Stop();
            dc->running.store(false);
        });
    }

    // ---- 主循环：取数据、混音、输出 ----
    std::vector<int32_t> take;
    std::vector<int16_t> out;

    while (runGate_.isRunning()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(cfg_.bufferMs));

        // 取各队列里最大的帧数：谁有数据按谁来，没数据的补静音。
        // 千万不能取最小值（见文件头说明）。
        // 取数据与 window token 捕获必须在同一 epoch 临界区内，避免
        // discard/reset/exchange 插在两者之间让旧样本拿到新 token。
        // 每次只混同一 peakEpoch 的段；旧 epoch 音频仍播放，但 token 无效。
        size_t frames = 0;
        uint64_t windowToken = ~uint64_t{0};
        {
            std::lock_guard<std::mutex> epochLk(impl_->epochMutex);
            uint64_t targetEpoch = 0;
            bool haveEpoch = false;
            for (auto& q : impl_->queues) {
                uint64_t frontEpoch = 0;
                if (q->frontEpoch(frontEpoch) &&
                    (!haveEpoch || frontEpoch < targetEpoch)) {
                    targetEpoch = frontEpoch;
                    haveEpoch = true;
                }
            }
            if (!haveEpoch) continue;

            for (auto& q : impl_->queues) {
                frames = (std::max)(frames, q->framesForEpoch(targetEpoch));
            }
            if (frames == 0) continue;

            take.assign(frames * 2, 0);
            for (auto& q : impl_->queues) {
                q->consumeEpoch(targetEpoch, frames * 2, take, 0);
            }
            if (targetEpoch == impl_->peakEpoch.load(std::memory_order_relaxed) &&
                tokenSource) {
                windowToken = tokenSource();
            }
        }

        // 限幅
        out.resize(frames * 2);
        // （这里原来还有一个 int peak 和逐样本求峰值 ——
        //   它是给已删除的 level.txt 打点用的，删掉打点后就成了死代码：
        //   算得出来、没有任何消费者，每个 chunk 白跑一遍取绝对值。
        //   主程序侧的峰值统计在 airplay_bridge.cpp 的 PeakWindow，
        //   那才是「采集电平」日志用的那份。2026-10-18 外部审查发现。）
        for (size_t f = 0; f < frames; ++f) {
            int32_t l = take[f * 2 + 0];
            int32_t r = take[f * 2 + 1];
            if (l > 32767)  l = 32767;
            if (l < -32768) l = -32768;
            if (r > 32767)  r = 32767;
            if (r < -32768) r = -32768;
            out[f * 2 + 0] = static_cast<int16_t>(l);
            out[f * 2 + 1] = static_cast<int16_t>(r);
        }

        // （这里原来每 2 秒往 LOCALAPPDATA 写一个 level.txt：峰值电平 +
        //   每个设备的 pulled/starved 计数。那是排查本地 ring 水位时的
        //   临时打点，**从没文档化过、也没有开关**，等于把调试代码发给了用户。
        //   它想回答的问题（ring 有没有被抽干）现在由 bridge.log 里的
        //   「音频丢帧」计数覆盖，所以整块删掉。2026-10-18。）

        if (cb) cb(out.data(), frames, windowToken);
    }

    for (auto& t : workers) if (t.joinable()) t.join();
    runGate_.requestStop();
}

void WasapiCapture::discardQueuedAudio(const std::function<void()>& onDiscarded) {
    if (!impl_) {
        if (onDiscarded) onDiscarded();
        return;
    }
    std::lock_guard<std::mutex> epochLk(impl_->epochMutex);
    const uint64_t newAudioEpoch =
        impl_->audioEpoch.fetch_add(1, std::memory_order_release) + 1;
    impl_->peakEpoch.fetch_add(1, std::memory_order_release);
    for (auto& d : impl_->devices) d->drainGate.request(newAudioEpoch);
    for (auto& q : impl_->queues) q->clear();
    // 与 run() 的 tokenSource 保持同一锁顺序：epochMutex -> PeakWindow::mutex。
    if (onDiscarded) onDiscarded();
}

void WasapiCapture::advancePeakEpoch(const std::function<void()>& onAdvanced) {
    if (!impl_) {
        if (onAdvanced) onAdvanced();
        return;
    }
    std::lock_guard<std::mutex> epochLk(impl_->epochMutex);
    impl_->peakEpoch.fetch_add(1, std::memory_order_release);
    // 不清音频队列：旧 epoch 块仍播放，但 run 会给它无效 window token。
    if (onAdvanced) onAdvanced();
}

void WasapiCapture::stop() {
    // 单一状态机切到 StopRequested：已在 run() 中的循环立即退出，
    // 尚未进入 run() 的 tryStart() 也会失败。重新 open() 是唯一 reset 入口。
    runGate_.requestStop();
    if (impl_) {
        for (auto& d : impl_->devices) {
            d->running.store(false);
            // ★ 唤醒 WaitForSingleObject，让 worker 立即走退出路径。
            //   原来只靠 200ms 超时轮询；设备失效时 client->Stop() 可能卡住，
            //   加上事件唤醒可以把 join 的等待缩到最短。
            //   （2026-11-28 外部审查 P2-5）
            if (d->event) SetEvent(d->event);
        }
    }
}

} // namespace fxchain
