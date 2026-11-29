// SPDX-License-Identifier: Apache-2.0
//
// mdns_records.h -- 按 owner/instance 关联 AirPlay PTR/SRV/TXT 记录。

#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fxchain {
namespace mdns_detail {

inline uint16_t read16(const uint8_t* p) {
    return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

inline bool readName(const uint8_t* buf, size_t len, size_t& pos,
                     std::string& out, int depth = 0) {
    out.clear();
    if (depth > 8) return false;
    size_t p = pos;
    bool jumped = false;
    size_t after = pos;
    while (p < len) {
        const uint8_t label = buf[p];
        if (label == 0) {
            ++p;
            if (!jumped) after = p;
            pos = after;
            return true;
        }
        if ((label & 0xC0) == 0xC0) {
            if (p + 1 >= len) return false;
            size_t offset = ((label & 0x3F) << 8) | buf[p + 1];
            if (offset >= len) return false;
            if (!jumped) { after = p + 2; jumped = true; }
            std::string tail;
            if (!readName(buf, len, offset, tail, depth + 1)) return false;
            if (!out.empty() && !tail.empty()) out += '.';
            out += tail;
            pos = after;
            return true;
        }
        ++p;
        if (p + label > len) return false;
        if (!out.empty()) out += '.';
        out.append(reinterpret_cast<const char*>(buf + p), label);
        p += label;
    }
    return false;
}

inline std::string lowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

} // namespace mdns_detail

// 本项目的单播 mDNS 查询 ID 固定为 0；响应必须回显 ID、QR=1，且问题区
// 要么为空，要么唯一问题为 _airplay._tcp.local PTR IN。
inline bool validMdnsResponseHeader(const uint8_t* buf, size_t len) {
    using namespace mdns_detail;
    if (!buf || len < 12 || read16(buf) != 0) return false;
    if ((read16(buf + 2) & 0x8000) == 0) return false;   // QR=response
    const uint16_t qd = read16(buf + 4);
    if (qd > 1) return false;
    if (qd == 0) return true;
    size_t pos = 12;
    std::string question;
    if (!readName(buf, len, pos, question) || lowerAscii(question) != "_airplay._tcp.local")
        return false;
    if (pos + 4 > len) return false;
    return read16(buf + pos) == 12 && read16(buf + pos + 2) == 1;
}

class MdnsAirPlayRecords {
public:
    explicit MdnsAirPlayRecords(bool preferIdentity = false)
        : preferIdentity_(preferIdentity) {}

    void addPtr(const std::string& owner, const std::string& target) {
        if (lower(owner) != "_airplay._tcp.local" ||
            !lower(target).ends_with("._airplay._tcp.local")) {
            return;
        }
        const std::string key = lower(target);
        for (const auto& existing : instances_)
            if (lower(existing) == key) return;
        if (instances_.size() >= kMaxInstances) return;
        if (cachedOwners_.find(key) == cachedOwners_.end() &&
            cachedOwners_.size() >= kMaxCachedOwners) {
            evictCandidateOwner();   // AirPlay PTR 优先挤掉无关候选 owner
        }
        if (cachedOwners_.find(key) == cachedOwners_.end() &&
            cachedOwners_.size() >= kMaxCachedOwners) return;
        cachedOwners_.insert(key);   // 已接受 PTR 的实例优先保留 SRV/TXT 缓存槽
        instanceOwners_.insert(key);
        instances_.push_back(target);
        airPlay2_ = true;
        refresh();
    }

    void addSrv(const std::string& owner, uint16_t port) {
        const std::string key = lower(owner);
        if (!admitOwner(key)) return;
        srvByOwner_[key] = port;
        refresh();
    }

    void addTxt(const std::string& owner, const std::vector<uint8_t>& txt) {
        const std::string key = lower(owner);
        const auto usedIt = txtBytesByOwner_.find(key);
        const size_t used = usedIt == txtBytesByOwner_.end() ? 0 : usedIt->second;
        const bool airPlayOwner = isAirPlayOwner(key);
        const size_t usedTotal = airPlayOwner ? totalAirPlayTxtBytes_ : totalTxtBytes_;
        const size_t totalLimit = airPlayOwner ? kMaxAirPlayTxtBytes : kMaxTotalTxtBytes;
        if (txt.size() > kMaxTxtBytesPerOwner - used ||
            txt.size() > totalLimit - usedTotal) return;
        if (!admitOwner(key)) return;
        txtBytesByOwner_[key] = used + txt.size();
        if (airPlayOwner) totalAirPlayTxtBytes_ += txt.size();
        else totalTxtBytes_ += txt.size();
        txtOwners_.insert(key);
        auto& values = txtByOwner_[key];
        size_t i = 0;
        while (i < txt.size()) {
            const uint8_t len = txt[i++];
            if (i + len > txt.size()) break;
            const std::string item(reinterpret_cast<const char*>(txt.data() + i), len);
            i += len;
            const size_t eq = item.find('=');
            if (eq == std::string::npos) continue;
            values[lower(item.substr(0, eq))] = item.substr(eq + 1);
        }
        refresh();
    }

    bool hasInstance() const { return !instance_.empty(); }
    bool hasSrv() const { return hasSrv_; }
    bool hasTxt() const { return hasTxt_; }
    bool ready() const { return hasInstance() && hasSrv_ && hasTxt_; }
    bool verified() const { return ready() && !txtValue("deviceid").empty(); }
    bool isAirPlay2() const { return airPlay2_; }
    size_t ownerCount() const { return cachedOwners_.size(); }
    size_t txtBytes() const { return totalTxtBytes_ + totalAirPlayTxtBytes_; }
    const std::string& instance() const { return instance_; }
    uint16_t port() const { return port_; }
    std::string txtValue(const std::string& key) const {
        const auto it = selectedTxt_.find(lower(key));
        return it == selectedTxt_.end() ? std::string() : it->second;
    }

private:
    static std::string lower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    static bool isAirPlayOwner(const std::string& key) {
        return key.ends_with("._airplay._tcp.local");
    }

    bool admitOwner(const std::string& key) {
        if (cachedOwners_.find(key) != cachedOwners_.end()) return true;
        if (cachedOwners_.size() >= kMaxCachedOwners && isAirPlayOwner(key))
            evictCandidateOwner();   // 合法 AirPlay 候选也优先挤掉无关 owner
        if (cachedOwners_.size() >= kMaxCachedOwners) return false;
        cachedOwners_.insert(key);
        return true;
    }

    void evictCandidateOwner() {
        for (auto it = cachedOwners_.begin(); it != cachedOwners_.end(); ++it) {
            if (instanceOwners_.find(*it) != instanceOwners_.end() || isAirPlayOwner(*it)) continue;
            const std::string key = *it;
            const auto bytes = txtBytesByOwner_.find(key);
            if (bytes != txtBytesByOwner_.end()) totalTxtBytes_ -= bytes->second;
            txtBytesByOwner_.erase(key);
            txtByOwner_.erase(key);
            txtOwners_.erase(key);
            srvByOwner_.erase(key);
            cachedOwners_.erase(it);
            return;
        }
    }

    void refresh() {
        instance_.clear();
        hasSrv_ = false;
        hasTxt_ = false;
        port_ = 0;
        selectedTxt_.clear();
        if (instances_.empty()) return;

        // discovery 选首个结构完整实例；probe 优先选首个同时带 deviceId 的
        // 完整实例。都不满足时保留首个名字用于诊断，后续记录可触发重选。
        auto complete = [&](size_t i) {
            const std::string key = lower(instances_[i]);
            return srvByOwner_.find(key) != srvByOwner_.end() &&
                   txtOwners_.find(key) != txtOwners_.end();
        };
        auto hasDeviceId = [&](size_t i) {
            const auto txt = txtByOwner_.find(lower(instances_[i]));
            if (txt == txtByOwner_.end()) return false;
            const auto id = txt->second.find("deviceid");
            return id != txt->second.end() && !id->second.empty();
        };
        size_t selected = 0;
        bool found = false;
        if (preferIdentity_) {
            for (size_t i = 0; i < instances_.size(); ++i) {
                if (complete(i) && hasDeviceId(i)) { selected = i; found = true; break; }
            }
        }
        if (!found) {
            for (size_t i = 0; i < instances_.size(); ++i) {
                if (complete(i)) { selected = i; break; }
            }
        }
        instance_ = instances_[selected];
        const std::string key = lower(instance_);
        const auto srv = srvByOwner_.find(key);
        hasSrv_ = srv != srvByOwner_.end();
        port_ = hasSrv_ ? srv->second : 0;
        hasTxt_ = txtOwners_.find(key) != txtOwners_.end();
        if (hasTxt_) {
            const auto txt = txtByOwner_.find(key);
            if (txt != txtByOwner_.end()) selectedTxt_ = txt->second;
        }
    }

    static constexpr size_t kMaxInstances = 32;
    static constexpr size_t kMaxCachedOwners = 128;
    static constexpr size_t kMaxTxtBytesPerOwner = 8192;
    static constexpr size_t kMaxTotalTxtBytes = 65536;
    static constexpr size_t kMaxAirPlayTxtBytes = 262144;
    bool preferIdentity_ = false;
    std::set<std::string> cachedOwners_;
    std::set<std::string> instanceOwners_;
    size_t totalTxtBytes_ = 0;
    size_t totalAirPlayTxtBytes_ = 0;
    std::map<std::string, size_t> txtBytesByOwner_;
    std::vector<std::string> instances_;
    std::string instance_;
    bool airPlay2_ = false;
    std::map<std::string, uint16_t> srvByOwner_;
    std::map<std::string, std::map<std::string, std::string>> txtByOwner_;
    std::set<std::string> txtOwners_;
    std::map<std::string, std::string> selectedTxt_;
    bool hasSrv_ = false;
    bool hasTxt_ = false;
    uint16_t port_ = 0;
};

} // namespace fxchain
