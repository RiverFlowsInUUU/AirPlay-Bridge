// SPDX-License-Identifier: Apache-2.0
//
// endpoint_status.h -- Windows 音频端点“明确不存在”判定。

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>   // E_NOTFOUND（IMMDeviceEnumerator::GetDevice 的正式返回值）

namespace fxchain {

inline bool isEndpointNotFound(HRESULT hr) {
    return hr == E_NOTFOUND || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

} // namespace fxchain
