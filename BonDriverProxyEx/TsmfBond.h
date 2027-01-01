// Combines the carriers of a multi carrier (extended TSMF) TLV stream.
// C++ port of recisdb-proxy bondriver/tsmf_bond.rs (the rules and the reasons for
// the phase search are described there). Standard library only, ASCII only, C++14.
#ifndef TSMFBOND_H
#define TSMFBOND_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace tsmf {

static const std::size_t PACKET = 188;
static const std::size_t SLOTS = 52;

static const std::size_t FRAME_BYTES = SLOTS * PACKET;
static const uint16_t TSMF_PID = 0x002f;
static const uint16_t DIVIDED_TLV_PID = 0x002d;
static const std::size_t SCORE_FRAMES = 8;
static const uint64_t ALIGN_WINDOW_MS = 200;
static const std::size_t MIN_GOOD_LINKS = 20;
static const std::size_t MAX_BUFFERED_FRAMES = 2400;
static const std::size_t TLV_MAX = 4 + 0xffff;

struct ExtHeader {
    uint8_t group_id = 0;
    uint8_t number_of_carriers = 0;
    uint8_t carrier_sequence = 0;
    uint8_t number_of_frames = 0;
    uint8_t frame_position = 0;
    int tlv_stream = 0; // 1..15, 0 = none
    uint8_t slot_stream[SLOTS] = {};

    inline bool is_multi_carrier() const {
        return group_id != 0 && group_id != 0xff &&
               number_of_carriers >= 2 && number_of_carriers < 0xff &&
               carrier_sequence >= 1 && carrier_sequence <= number_of_carriers;
    }
};

inline uint16_t pid_of(const uint8_t* p) {
    return static_cast<uint16_t>(((p[1] & 0x1f) << 8) | p[2]);
}

inline uint32_t crc32_mpeg2(const uint8_t* data, std::size_t len) {
    uint32_t crc = 0xffffffffu;
    for (std::size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]) << 24;
        for (int k = 0; k < 8; ++k) {
            crc = (crc & 0x80000000u) != 0 ? (crc << 1) ^ 0x04c11db7u : (crc << 1);
        }
    }
    return crc;
}

inline bool parse_header(const uint8_t* p, std::size_t len, ExtHeader& out) {
    if (len < PACKET || p[0] != 0x47 || pid_of(p) != TSMF_PID || (p[3] & 0xf0) != 0x10) {
        return false;
    }
    uint16_t sync = static_cast<uint16_t>(((p[4] << 8) | p[5]) & 0x1fff);
    if (sync != 0x1a86 && sync != 0x0579) return false;
    if (crc32_mpeg2(p + 4, PACKET - 4) != 0) return false;
    uint16_t status = static_cast<uint16_t>((p[7] << 8) | p[8]);
    uint16_t types = static_cast<uint16_t>((p[125] << 8) | p[126]);
    int tlv_stream = 0;
    for (unsigned i = 0; i < 15; ++i) {
        uint16_t bit = static_cast<uint16_t>(0x8000u >> i);
        if ((status & bit) != 0 && (types & bit) == 0) { tlv_stream = static_cast<int>(i) + 1; break; }
    }
    ExtHeader h;
    h.group_id = p[127];
    h.number_of_carriers = p[128];
    h.carrier_sequence = p[129];
    h.number_of_frames = static_cast<uint8_t>(p[130] >> 4);
    h.frame_position = static_cast<uint8_t>(p[130] & 0x0f);
    h.tlv_stream = tlv_stream;
    for (std::size_t i = 0; i < SLOTS; ++i) {
        uint8_t b = p[73 + i / 2];
        h.slot_stream[i] = (i & 1) == 0 ? static_cast<uint8_t>(b >> 4) : static_cast<uint8_t>(b & 0x0f);
    }
    out = h;
    return true;
}

inline bool find_header(const uint8_t* data, std::size_t len, ExtHeader& out) {
    std::size_t limit = std::min<std::size_t>(PACKET, len);
    std::size_t start = 0;
    bool found = false;
    for (std::size_t o = 0; o < limit; ++o) {
        bool ok = true;
        for (std::size_t k = 0; k < 3; ++k) {
            std::size_t idx = o + k * PACKET;
            if (idx >= len || data[idx] != 0x47) { ok = false; break; }
        }
        if (ok) { start = o; found = true; break; }
    }
    if (!found) return false;
    for (std::size_t off = start; off + PACKET <= len; off += PACKET) {
        if (parse_header(data + off, PACKET, out)) return true;
    }
    return false;
}

inline bool find_last_header(const uint8_t* data, std::size_t len, ExtHeader& out) {
    std::size_t limit = std::min<std::size_t>(PACKET, len);
    std::size_t start = 0;
    bool found = false;
    for (std::size_t o = 0; o < limit; ++o) {
        bool ok = true;
        for (std::size_t k = 0; k < 3; ++k) {
            std::size_t idx = o + k * PACKET;
            if (idx >= len || data[idx] != 0x47) { ok = false; break; }
        }
        if (ok) { start = o; found = true; break; }
    }
    if (!found) return false;
    if (len < start + PACKET) return false;
    std::size_t last = start + ((len - start) / PACKET) * PACKET; // first byte after last chunk
    for (std::size_t off = last; off >= start + PACKET; off -= PACKET) {
        std::size_t begin = off - PACKET;
        if (parse_header(data + begin, PACKET, out)) return true;
        if (begin == start) break;
    }
    return false;
}

struct Frame {
    ExtHeader header{};
    std::vector<uint8_t> slots;
    uint64_t arrival = 0;
    bool gap_before = false;
};

struct CarrierInput {
    std::vector<uint8_t> partial;
    bool has_building = false;
    Frame building{};
    std::deque<Frame> frames;
    bool gap = false;
    uint64_t headers = 0;
    uint64_t complete_frames = 0;
    uint64_t incomplete_frames = 0;
    uint64_t discarded_frames = 0;
    uint64_t sync_losses = 0;

    inline void push(const uint8_t* bytes, std::size_t len, uint64_t now) {
        partial.insert(partial.end(), bytes, bytes + len);
        std::size_t off = 0;
        while (partial.size() - off >= PACKET) {
            if (partial[off] != 0x47) {
                std::size_t plen = partial.size();
                bool have_next = false;
                std::size_t next = 0;
                for (std::size_t i = off + 1; i < plen; ++i) {
                    if (partial[i] == 0x47 && (i + PACKET >= plen || partial[i + PACKET] == 0x47)) {
                        have_next = true; next = i; break;
                    }
                }
                gap = true;
                ++sync_losses;
                has_building = false;
                building = Frame{};
                if (have_next) { off = next; continue; }
                off = plen; break;
            }
            uint8_t packet[PACKET];
            std::copy_n(partial.data() + off, PACKET, packet);
            off += PACKET;
            packet_fn(packet, now);
        }
        if (off != 0) partial.erase(partial.begin(), partial.begin() + static_cast<std::ptrdiff_t>(off));
    }

    inline void packet_fn(const uint8_t* p, uint64_t now) {
        ExtHeader header;
        if (parse_header(p, PACKET, header)) {
            ++headers;
            if (has_building) {
                if (building.slots.size() == FRAME_BYTES) {
                    frames.push_back(std::move(building));
                    ++complete_frames;
                } else {
                    gap = true;
                    ++incomplete_frames;
                }
                has_building = false;
                building = Frame{};
            }
            if (frames.size() > MAX_BUFFERED_FRAMES) {
                frames.pop_front();
                ++discarded_frames;
                if (!frames.empty()) frames.front().gap_before = true;
            }
            building.header = header;
            building.slots.clear();
            building.slots.reserve(FRAME_BYTES);
            building.arrival = now;
            building.gap_before = gap;
            gap = false;
            has_building = true;
            return;
        }
        if (has_building && building.slots.size() < FRAME_BYTES) {
            building.slots.insert(building.slots.end(), p, p + PACKET);
        } else if (has_building) {
            has_building = false;
            building = Frame{};
            gap = true;
            ++incomplete_frames;
        }
    }
};

class TlvAssembler {
public:
    std::vector<uint8_t> cur;
    bool active = false;
    uint64_t good = 0;
    uint64_t bad = 0;

    inline void reset() { cur.clear(); active = false; }

    inline void feed(const uint8_t* p, std::vector<uint8_t>& out) {
        if (p[0] != 0x47 || (p[1] & 0x80) != 0 || pid_of(p) != DIVIDED_TLV_PID) {
            reset(); return;
        }
        if ((p[1] & 0x40) != 0) {
            std::size_t start = 4 + static_cast<std::size_t>(p[3]);
            if (start == PACKET) {
                if (active) {
                    cur.insert(cur.end(), p + 4, p + PACKET);
                    emit(out);
                }
                cur.clear(); active = true; return;
            }
            if (start > PACKET) { reset(); return; }
            if (active) {
                cur.insert(cur.end(), p + 4, p + start);
                emit(out);
            }
            cur.clear();
            cur.insert(cur.end(), p + start, p + PACKET);
            active = true;
        } else if (active) {
            cur.insert(cur.end(), p + 3, p + PACKET);
            if (cur.size() > 2 * TLV_MAX) reset();
        }
    }

    inline void emit(std::vector<uint8_t>& out) {
        if (cur.empty()) return;
        std::size_t q = 0;
        while (q + 4 <= cur.size() && cur[q] == 0x7f) {
            q += 4 + (static_cast<std::size_t>(cur[q + 2]) << 8) + cur[q + 3];
        }
        if (q == cur.size()) { out.insert(out.end(), cur.begin(), cur.end()); ++good; }
        else { ++bad; }
    }
};

inline std::pair<std::size_t, std::size_t> score_links(const std::vector<const uint8_t*>& packets) {
    std::vector<uint8_t> buf;
    buf.reserve(packets.size() * 185);
    std::vector<std::pair<std::size_t, bool>> starts;
    for (const uint8_t* p : packets) {
        if (pid_of(p) != DIVIDED_TLV_PID) {
            buf.insert(buf.end(), 185, 0);
            continue;
        }
        if ((p[1] & 0x40) != 0) {
            starts.emplace_back(buf.size() + p[3], p[3] != 0);
            buf.insert(buf.end(), p + 4, p + PACKET);
        } else {
            buf.insert(buf.end(), p + 3, p + PACKET);
        }
    }
    if (starts.empty()) return {0, 0};
    std::size_t last = starts.back().first;
    std::size_t good = 0, bad = 0;
    for (std::size_t si = 0; si + 1 < starts.size(); ++si) {
        std::size_t s = starts[si].first;
        std::size_t q = s;
        bool have_result = false;
        bool result = false;
        for (int iter = 0; iter < 64; ++iter) {
            if (q + 4 > buf.size() || buf[q] != 0x7f) { have_result = true; result = false; break; }
            q += 4 + (static_cast<std::size_t>(buf[q + 2]) << 8) + buf[q + 3];
            if (q > s) {
                auto it = std::lower_bound(starts.begin(), starts.end(), q,
                    [](const std::pair<std::size_t, bool>& pr, std::size_t v) { return pr.first < v; });
                if (it != starts.end() && it->first == q) {
                    if (it->second) { have_result = true; result = true; }
                    else { have_result = false; }
                    break;
                }
            }
            if (q >= last) break;
        }
        if (have_result && result) ++good;
        else if (have_result) ++bad;
    }
    return {good, bad};
}

struct CarrierStats {
    uint64_t headers = 0;
    uint64_t complete_frames = 0;
    uint64_t incomplete_frames = 0;
    uint64_t discarded_frames = 0;
    uint64_t sync_losses = 0;
    std::size_t queued_frames = 0;
    inline bool operator==(const CarrierStats& o) const {
        return headers == o.headers && complete_frames == o.complete_frames &&
               incomplete_frames == o.incomplete_frames && discarded_frames == o.discarded_frames &&
               sync_losses == o.sync_losses && queued_frames == o.queued_frames;
    }
    inline bool operator!=(const CarrierStats& o) const { return !(*this == o); }
};

struct BondStats {
    bool synced = false;
    uint64_t resyncs = 0;
    uint64_t tlv_good = 0;
    uint64_t tlv_bad = 0;
    std::vector<CarrierStats> carriers;
};

class BondCombiner {
public:
    explicit BondCombiner(std::size_t carriers) : carriers_(carriers) {}

    inline void push(std::size_t carrier, const uint8_t* data, std::size_t len, uint64_t now_ms) {
        carriers_[carrier].push(data, len, now_ms);
    }

    inline std::size_t pump() {
        if (!synced_) try_sync();
        while (synced_ && std::all_of(carriers_.begin(), carriers_.end(),
                [](const CarrierInput& c) { return !c.frames.empty(); })) {
            uint8_t pos = carriers_[0].frames.front().header.frame_position;
            bool lost = std::any_of(carriers_.begin(), carriers_.end(), [&](const CarrierInput& c) {
                const Frame& f = c.frames.front();
                return f.gap_before || f.header.frame_position != pos;
            });
            if (lost) { lose_sync(); break; }
            std::vector<Frame> frames;
            frames.reserve(carriers_.size());
            for (CarrierInput& c : carriers_) { frames.push_back(std::move(c.frames.front())); c.frames.pop_front(); }
            int stream = frames[0].header.tlv_stream;
            if (stream == 0) continue;
            uint64_t good0 = tlv_.good, bad0 = tlv_.bad;
            for (std::size_t k = 0; k < SLOTS; ++k) {
                for (const Frame& f : frames) {
                    if (f.header.slot_stream[k] == stream) {
                        tlv_.feed(f.slots.data() + k * PACKET, out_);
                    }
                }
            }
            window_.first += tlv_.good - good0;
            window_.second += tlv_.bad - bad0;
            if (window_.first + window_.second >= 400) {
                if (window_.second * 2 > window_.first + window_.second) { lose_sync(); break; }
                window_ = {0, 0};
            }
        }
        return pending();
    }

    inline std::size_t read(uint8_t* buf, std::size_t len) {
        std::size_t n = std::min<std::size_t>(len, pending());
        if (n != 0) std::copy_n(out_.data() + out_pos_, n, buf);
        out_pos_ += n;
        if (out_pos_ == out_.size()) { out_.clear(); out_pos_ = 0; }
        return n;
    }

    inline std::size_t pending() const { return out_.size() - out_pos_; }

    inline void clear() {
        for (CarrierInput& c : carriers_) c = CarrierInput{};
        out_.clear(); out_pos_ = 0;
        tlv_.reset();
        synced_ = false;
        last_tried_valid_ = false;
        last_tried_ = 0;
        window_ = {0, 0};
    }

    inline BondStats stats() const {
        BondStats s;
        s.synced = synced_;
        s.resyncs = resyncs_;
        s.tlv_good = tlv_.good;
        s.tlv_bad = tlv_.bad;
        for (const CarrierInput& c : carriers_) {
            CarrierStats cs;
            cs.headers = c.headers;
            cs.complete_frames = c.complete_frames;
            cs.incomplete_frames = c.incomplete_frames;
            cs.discarded_frames = c.discarded_frames;
            cs.sync_losses = c.sync_losses;
            cs.queued_frames = c.frames.size();
            s.carriers.push_back(cs);
        }
        return s;
    }

private:
    std::vector<CarrierInput> carriers_;
    bool synced_ = false;
    TlvAssembler tlv_;
    std::vector<uint8_t> out_;
    std::size_t out_pos_ = 0;
    uint64_t resyncs_ = 0;
    bool last_tried_valid_ = false;
    uint64_t last_tried_ = 0;
    std::pair<uint64_t, uint64_t> window_{0, 0};

    inline void lose_sync() {
        synced_ = false;
        ++resyncs_;
        tlv_.reset();
        window_ = {0, 0};
        for (CarrierInput& c : carriers_) if (!c.frames.empty()) c.frames.pop_front();
    }

    inline static std::vector<std::size_t> candidates(const CarrierInput& c) {
        std::vector<std::size_t> out;
        std::size_t n = c.frames.size();
        if (n <= SCORE_FRAMES - 1) return out;
        for (std::size_t i = 0; i + SCORE_FRAMES - 1 < n; ++i) {
            if (c.frames[i].header.frame_position != 0) continue;
            bool ok = true;
            for (std::size_t j = i + 1; j < i + SCORE_FRAMES; ++j) {
                if (c.frames[j].gap_before) { ok = false; break; }
            }
            if (ok) out.push_back(i);
        }
        return out;
    }

    inline void try_sync() {
        std::vector<std::vector<std::size_t>> lists;
        for (const CarrierInput& c : carriers_) lists.push_back(candidates(c));
        if (std::any_of(lists.begin(), lists.end(), [](const auto& l) { return l.empty(); })) { trim(); return; }
        std::vector<uint64_t> newest;
        for (const CarrierInput& c : carriers_) newest.push_back(c.frames.back().arrival);
        bool have_pick = false;
        std::size_t pick = 0;
        for (std::size_t i : lists[0]) {
            uint64_t t = carriers_[0].frames[i].arrival;
            if (last_tried_valid_ && !(t > last_tried_)) continue;
            bool ok = true;
            for (std::size_t ci = 1; ci < newest.size(); ++ci) {
                if (!(newest[ci] >= t && newest[ci] - t >= ALIGN_WINDOW_MS)) { ok = false; break; }
            }
            if (ok) { have_pick = true; pick = i; break; }
        }
        if (!have_pick) { trim(); return; }
        uint64_t t0 = carriers_[0].frames[pick].arrival;
        last_tried_valid_ = true;
        last_tried_ = t0;
        std::vector<std::vector<std::size_t>> nearby;
        for (std::size_t ci = 1; ci < carriers_.size(); ++ci) {
            std::vector<std::size_t> v;
            for (std::size_t i : lists[ci]) {
                uint64_t t = carriers_[ci].frames[i].arrival;
                bool in_window = (t <= t0 && t0 - t <= ALIGN_WINDOW_MS) || (t > t0 && t - t0 <= ALIGN_WINDOW_MS);
                if (in_window) v.push_back(i);
            }
            nearby.push_back(std::move(v));
        }
        if (std::any_of(nearby.begin(), nearby.end(), [](const auto& l) { return l.empty(); })) { trim(); return; }

        bool have_best = false;
        std::size_t best_good = 0, best_bad = 0;
        std::vector<std::size_t> best_starts;
        std::vector<std::size_t> idx(nearby.size(), 0);
        while (true) {
            std::vector<std::size_t> starts;
            starts.push_back(pick);
            for (std::size_t ci = 0; ci < nearby.size(); ++ci) starts.push_back(nearby[ci][idx[ci]]);
            auto sc = score(starts);
            if (!have_best || static_cast<int64_t>(sc.first) - static_cast<int64_t>(sc.second) >
                               static_cast<int64_t>(best_good) - static_cast<int64_t>(best_bad)) {
                have_best = true; best_good = sc.first; best_bad = sc.second; best_starts = starts;
            }
            if (nearby.empty()) break;
            std::size_t ci = 0;
            while (true) {
                if (ci == nearby.size()) break;
                ++idx[ci];
                if (idx[ci] < nearby[ci].size()) break;
                idx[ci] = 0;
                ++ci;
            }
            if (ci == nearby.size()) break;
        }
        if (have_best && best_good >= MIN_GOOD_LINKS && best_bad * 10 <= best_good) {
            for (std::size_t ci = 0; ci < best_starts.size(); ++ci) {
                for (std::size_t s = 0; s < best_starts[ci]; ++s) carriers_[ci].frames.pop_front();
                if (!carriers_[ci].frames.empty()) carriers_[ci].frames.front().gap_before = false;
            }
            synced_ = true;
            tlv_.reset();
            window_ = {0, 0};
            last_tried_valid_ = false;
            return;
        }
        trim();
    }

    inline std::pair<std::size_t, std::size_t> score(const std::vector<std::size_t>& starts) {
        int stream = carriers_[0].frames[starts[0]].header.tlv_stream;
        if (stream == 0) return {0, 0};
        std::vector<const uint8_t*> packets;
        packets.reserve(SCORE_FRAMES * SLOTS * starts.size());
        for (std::size_t f = 0; f < SCORE_FRAMES; ++f) {
            for (std::size_t k = 0; k < SLOTS; ++k) {
                for (std::size_t ci = 0; ci < starts.size(); ++ci) {
                    const Frame& frame = carriers_[ci].frames[starts[ci] + f];
                    if (frame.header.slot_stream[k] == stream)
                        packets.push_back(frame.slots.data() + k * PACKET);
                }
            }
        }
        return score_links(packets);
    }

    inline void trim() {
        bool have = false;
        uint64_t newest = 0;
        for (const CarrierInput& c : carriers_) {
            if (!c.frames.empty() && (!have || c.frames.back().arrival > newest)) { newest = c.frames.back().arrival; have = true; }
        }
        if (!have || newest < 2000) return;
        uint64_t limit = newest - 2000;
        for (CarrierInput& c : carriers_) {
            while (!c.frames.empty() && c.frames.front().arrival < limit) c.frames.pop_front();
        }
    }
};

} // namespace tsmf

#endif
