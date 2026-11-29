// SPDX-License-Identifier: Apache-2.0
//
// endpoint_status_test.cpp -- 端点不存在 HRESULT 分类回归。

#include "endpoint_status.h"

#include <cstdio>

using namespace fxchain;

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char* why) {
        if (!condition) {
            ++failures;
            std::printf("      FAIL  %s\n", why);
        }
    };

    check(isEndpointNotFound(E_NOTFOUND), "E_NOTFOUND 视为明确不存在");
    check(isEndpointNotFound(HRESULT_FROM_WIN32(ERROR_NOT_FOUND)),
          "ERROR_NOT_FOUND 视为明确不存在");
    check(!isEndpointNotFound(E_FAIL), "E_FAIL 不能视为端点不存在");
    check(!isEndpointNotFound(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)),
          "权限/COM 瞬态失败不能视为端点不存在");
    check(!isEndpointNotFound(S_OK), "S_OK 不能视为端点不存在");

    std::printf("\n结果: %d/5 通过，%d 失败\n", 5 - failures, failures);
    return failures ? 1 : 0;
}
