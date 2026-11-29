// SPDX-License-Identifier: Apache-2.0
//
// mdns_records_test.cpp -- AirPlay PTR/SRV/TXT owner 关联回归。

#include "mdns_records.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace fxchain;

namespace {
int g_fail = 0;
int g_checks = 0;
void check(bool condition, const char* why) {
    ++g_checks;
    if (!condition) {
        ++g_fail;
        std::printf("      FAIL  %s\n", why);
    }
}
std::vector<uint8_t> txt(std::initializer_list<std::string> items) {
    std::vector<uint8_t> out;
    for (const auto& item : items) {
        out.push_back(static_cast<uint8_t>(item.size()));
        out.insert(out.end(), item.begin(), item.end());
    }
    return out;
}
void put16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value & 0xFF));
}
void putName(std::vector<uint8_t>& out, const std::string& name) {
    size_t start = 0;
    while (start < name.size()) {
        const size_t dot = name.find('.', start);
        const size_t end = dot == std::string::npos ? name.size() : dot;
        out.push_back(static_cast<uint8_t>(end - start));
        out.insert(out.end(), name.begin() + start, name.begin() + end);
        start = end + 1;
    }
    out.push_back(0);
}
std::vector<uint8_t> response(uint16_t id, uint16_t flags, uint16_t qd,
                              const std::string& question = {}) {
    std::vector<uint8_t> out;
    put16(out, id); put16(out, flags); put16(out, qd);
    put16(out, 0); put16(out, 0); put16(out, 0);
    if (qd) {
        putName(out, question);
        put16(out, 12); put16(out, 1);
    }
    return out;
}
} // namespace

int main() {
    const std::string inst = "Living Room._airplay._tcp.local";
    const std::string info = "_device-info._tcp.local";

    std::puts("\n1. 无关 TXT/SRV 不能提前满足");
    {
        MdnsAirPlayRecords r;
        r.addTxt(info, txt({"model=AudioAccessory9,1", "deviceid=WRONG"}));
        r.addSrv(info, 9999);
        r.addPtr("_airplay._tcp.local", inst);
        check(r.hasInstance(), "AirPlay PTR 建立实例");
        check(!r.hasSrv() && !r.hasTxt() && !r.ready(), "无关记录不满足 SRV/TXT");
        r.addSrv(inst, 7000);
        check(r.hasSrv() && !r.hasTxt(), "跨实例 SRV 不串");
        r.addTxt(inst, txt({"model=AudioAccessory5,1", "deviceid=RIGHT"}));
        check(r.ready() && !r.txtValue("deviceid").empty(), "实例 SRV+TXT+deviceId 完整");
        check(r.port() == 7000, "端口来自实例 SRV");
        check(r.txtValue("model") == "AudioAccessory5,1" &&
              r.txtValue("deviceid") == "RIGHT", "身份来自实例 TXT");
    }

    std::puts("\n2. SRV/TXT 先于 PTR");
    {
        MdnsAirPlayRecords r;
        r.addSrv(inst, 7000);
        r.addTxt(inst, txt({"deviceid=EARLY"}));
        check(!r.hasInstance() && !r.ready(), "无 PTR 时不提前 ready");
        r.addPtr("_airplay._tcp.local", inst);
        check(r.ready() && r.txtValue("deviceid") == "EARLY",
              "PTR 后正确关联早期记录");
    }

    std::puts("\n3. RAOP PTR 不置 AP2");
    {
        MdnsAirPlayRecords r;
        r.addPtr("_raop._tcp.local", "Legacy._raop._tcp.local");
        check(!r.hasInstance() && !r.isAirPlay2(), "RAOP PTR 不建立 AirPlay 2 实例");
        r.addPtr("_airplay._tcp.local", "Wrong._raop._tcp.local");
        check(!r.hasInstance(), "AirPlay PTR 的目标也必须是 AirPlay 实例名");
    }

    std::puts("\n4. 缺 deviceId 不算身份验证");
    {
        MdnsAirPlayRecords r;
        r.addPtr("_airplay._tcp.local", inst);
        r.addSrv(inst, 7000);
        r.addTxt(inst, txt({"model=AudioAccessory5,1"}));
        check(r.ready(), "结构记录完整");
        check(r.txtValue("deviceid").empty(), "缺 deviceId 不构成 probe 身份验证");
    }

    std::puts("\n5. owner 大小写不敏感");
    {
        MdnsAirPlayRecords r;
        r.addPtr("_AirPlay._TCP.Local", "Room._AirPlay._TCP.Local");
        r.addSrv("ROOM._airplay._tcp.local", 7000);
        r.addTxt("room._AIRPLAY._tcp.local", txt({"deviceid=CASE"}));
        check(r.ready() && !r.txtValue("deviceid").empty() && r.isAirPlay2(),
              "大小写混写仍正确关联");
    }

    std::puts("\n6. 多实例选择首个完整记录");
    {
        const std::string first = "First._airplay._tcp.local";
        const std::string second = "Second._airplay._tcp.local";
        MdnsAirPlayRecords r;
        r.addPtr("_airplay._tcp.local", first);
        r.addSrv(first, 7000);   // 第一实例缺 TXT
        r.addPtr("_airplay._tcp.local", second);
        r.addSrv(second, 7001);
        r.addTxt(second, txt({"deviceid=SECOND"}));
        check(r.ready() && r.instance() == second && r.port() == 7001 &&
              r.txtValue("deviceid") == "SECOND", "首实例不完整时选择后续完整实例");
        r.addTxt(first, txt({"deviceid=FIRST"}));
        check(r.ready() && r.instance() == first && r.txtValue("deviceid") == "FIRST",
              "首实例后来完整时按顺序切回首个完整实例");
    }
    {
        const std::string first = "First._airplay._tcp.local";
        const std::string second = "Second._airplay._tcp.local";
        MdnsAirPlayRecords r;
        r.addSrv(second, 7001);
        r.addTxt(second, txt({"deviceid=EARLY"}));
        r.addPtr("_airplay._tcp.local", first);
        r.addPtr("_airplay._tcp.local", second);
        check(r.ready() && r.instance() == second && r.txtValue("deviceid") == "EARLY",
              "第二实例的早期 SRV/TXT 与后续 PTR 正确关联");
    }
    {
        const std::string a = "A._airplay._tcp.local";
        const std::string b = "B._airplay._tcp.local";
        const std::string c = "C._airplay._tcp.local";
        MdnsAirPlayRecords r;
        r.addPtr("_airplay._tcp.local", a);
        r.addPtr("_airplay._tcp.local", b);
        r.addPtr("_airplay._tcp.local", c);
        r.addSrv(c, 7002);
        r.addTxt(c, txt({"deviceid=THIRD"}));
        check(r.ready() && r.instance() == c && r.port() == 7002,
              "跳过多个不完整实例选择第三个");
        r.addPtr("_AIRPLAY._TCP.LOCAL", "c._airplay._tcp.local");
        check(r.instance() == c, "重复 PTR 大小写变体去重");
    }

    std::puts("\n7. probe 多实例身份选择与上界");
    {
        const std::string first = "NoId._airplay._tcp.local";
        const std::string second = "WithId._airplay._tcp.local";
        MdnsAirPlayRecords r(true);
        r.addPtr("_airplay._tcp.local", first);
        r.addSrv(first, 7000);
        r.addTxt(first, txt({"model=AudioAccessory5,1"}));
        r.addPtr("_airplay._tcp.local", second);
        r.addSrv(second, 7001);
        r.addTxt(second, txt({"deviceid=SECOND"}));
        check(r.verified() && r.instance() == second && r.port() == 7001,
              "probe 跳过缺 deviceId 的完整实例选择有身份实例");
    }
    {
        MdnsAirPlayRecords r;
        for (int i = 0; i < 40; ++i)
            r.addPtr("_airplay._tcp.local", "I" + std::to_string(i) + "._airplay._tcp.local");
        r.addSrv("I39._airplay._tcp.local", 7000);
        r.addTxt("I39._airplay._tcp.local", txt({"deviceid=OVERFLOW"}));
        check(!r.ready(), "实例数达到上限后丢弃后续 PTR");
    }
    {
        const std::string inst = "Cap._airplay._tcp.local";
        MdnsAirPlayRecords r;
        r.addPtr("_airplay._tcp.local", inst);
        r.addSrv(inst, 7000);
        r.addTxt(inst, std::vector<uint8_t>(9000, uint8_t('x')));
        check(!r.hasTxt(), "单 owner TXT 总量超过上限时丢弃");
    }
    {
        const std::string inst = "Update._airplay._tcp.local";
        MdnsAirPlayRecords r;
        r.addPtr("_airplay._tcp.local", inst);
        r.addSrv(inst, 7000);
        r.addSrv(inst, 7001);
        r.addTxt(inst, txt({"deviceid=OLD", "model=AudioAccessory5,1"}));
        r.addTxt(inst, txt({"deviceid=NEW"}));
        check(r.ready() && r.port() == 7001 && r.txtValue("deviceid") == "NEW" &&
              r.txtValue("model") == "AudioAccessory5,1",
              "后到 SRV 覆盖端口，TXT 同 key 覆盖且分段合并");
    }

    std::puts("\n8. 响应头 ID/QR/question 校验");
    {
        const auto valid = response(0, 0x8000, 1, "_airplay._tcp.local");
        check(validMdnsResponseHeader(valid.data(), valid.size()), "合法单播响应头");
        const auto noQuestion = response(0, 0x8000, 0);
        check(validMdnsResponseHeader(noQuestion.data(), noQuestion.size()), "允许无问题区响应");
        const auto wrongId = response(1, 0x8000, 1, "_airplay._tcp.local");
        check(!validMdnsResponseHeader(wrongId.data(), wrongId.size()), "错误 ID 拒绝");
        const auto query = response(0, 0x0000, 1, "_airplay._tcp.local");
        check(!validMdnsResponseHeader(query.data(), query.size()), "QR=0 查询包拒绝");
        const auto wrongQuestion = response(0, 0x8000, 1, "_raop._tcp.local");
        check(!validMdnsResponseHeader(wrongQuestion.data(), wrongQuestion.size()), "错误服务问题拒绝");
        const auto tooMany = response(0, 0x8000, 2, "_airplay._tcp.local");
        check(!validMdnsResponseHeader(tooMany.data(), tooMany.size()), "多问题区拒绝");
        check(!validMdnsResponseHeader(valid.data(), valid.size() - 1), "截断问题区拒绝");
    }

    std::printf("\n结果: %d/%d 通过，%d 失败\n",
                g_checks - g_fail, g_checks, g_fail);
    return g_fail ? 1 : 0;
}
