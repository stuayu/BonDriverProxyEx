#include "TsmfBond.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace tsmf;

static const char* g_test = "";
#define CHECK(cond) do { if (!(cond)) { std::printf("%s:%d: %s\n", g_test, __LINE__, #cond); std::exit(1); } } while (0)

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed) {}
    uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
};

static std::vector<uint8_t> tlv_stream(Rng& rng, std::size_t bytes) {
    std::vector<uint8_t> out;
    while (out.size() < bytes) {
        uint8_t kind; std::size_t len;
        if (rng.next() % 3 == 0) { kind = 0xff; len = static_cast<std::size_t>(rng.next() % 120); }
        else { kind = 0x03; len = 900 + static_cast<std::size_t>(rng.next() % 700); }
        out.push_back(0x7f); out.push_back(kind);
        out.push_back(static_cast<uint8_t>(len >> 8)); out.push_back(static_cast<uint8_t>(len));
        for (std::size_t i = 0; i < len; ++i) out.push_back(static_cast<uint8_t>(rng.next()));
    }
    return out;
}

static std::vector<std::array<uint8_t, PACKET>> divide(const std::vector<uint8_t>& stream) {
    std::vector<std::size_t> starts;
    std::size_t q = 0;
    while (q + 4 <= stream.size()) {
        starts.push_back(q);
        q += 4 + (static_cast<std::size_t>(stream[q + 2]) << 8) + stream[q + 3];
    }
    std::vector<std::array<uint8_t, PACKET>> packets;
    std::size_t pos = 0, si = 0;
    while (pos < stream.size()) {
        std::array<uint8_t, PACKET> p{}; // zero-filled
        p[0] = 0x47; p[2] = 0x2d;
        while (si < starts.size() && starts[si] < pos) ++si;
        bool have_next = si < starts.size() && starts[si] < pos + 184;
        if (have_next) {
            std::size_t s = starts[si];
            p[1] = 0x40; p[3] = static_cast<uint8_t>(s - pos);
            std::size_t n = std::min<std::size_t>(stream.size() - pos, 184);
            std::copy_n(stream.data() + pos, n, p.data() + 4);
            pos += 184;
        } else {
            std::size_t n = std::min<std::size_t>(stream.size() - pos, 185);
            std::copy_n(stream.data() + pos, n, p.data() + 3);
            pos += 185;
        }
        packets.push_back(p);
    }
    return packets;
}

static std::array<uint8_t, PACKET> header(uint8_t group, uint8_t carriers, uint8_t seq, uint8_t pos) {
    std::array<uint8_t, PACKET> p; p.fill(0xff);
    p[0] = 0x47; p[1] = 0x00; p[2] = 0x2f; p[3] = 0x10;
    p[4] = 0xfa; p[5] = 0x86; p[6] = 0xe2; p[7] = 0x80; p[8] = 0x01;
    for (std::size_t i = 73; i < 99; ++i) p[i] = 0x11;
    p[124] = 0xf0; p[125] = 0x7f; p[126] = 0xfe;
    p[127] = group; p[128] = carriers; p[129] = seq; p[130] = static_cast<uint8_t>(0x40 | pos);
    uint32_t crc = crc32_mpeg2(p.data() + 4, 180);
    p[184] = static_cast<uint8_t>(crc >> 24); p[185] = static_cast<uint8_t>(crc >> 16);
    p[186] = static_cast<uint8_t>(crc >> 8); p[187] = static_cast<uint8_t>(crc);
    return p;
}

static std::vector<std::vector<uint8_t>> split(const std::vector<std::array<uint8_t, PACKET>>& packets, std::size_t carriers) {
    std::size_t per_frame = SLOTS * carriers;
    std::size_t frames = packets.size() / per_frame;
    std::vector<std::vector<uint8_t>> out(carriers);
    for (std::size_t f = 0; f < frames; ++f) {
        for (std::size_t c = 0; c < carriers; ++c) {
            auto h = header(8, static_cast<uint8_t>(carriers), static_cast<uint8_t>(c + 1), static_cast<uint8_t>(f % 4));
            out[c].insert(out[c].end(), h.begin(), h.end());
            for (std::size_t k = 0; k < SLOTS; ++k) {
                const auto& pkt = packets[f * per_frame + k * carriers + c];
                out[c].insert(out[c].end(), pkt.begin(), pkt.end());
            }
        }
    }
    return out;
}

struct RunResult { std::vector<uint8_t> stream; std::vector<uint8_t> out; BondCombiner comb; };
static RunResult run(const std::vector<std::size_t>& skip_frames, std::size_t chunk, bool has_drop, uint64_t drop_at) {
    Rng rng(0x123456789abcdef1ULL);
    auto stream = tlv_stream(rng, 6000000);
    auto packets = divide(stream);
    auto raw = split(packets, skip_frames.size());
    BondCombiner comb(raw.size());
    std::vector<std::size_t> offs;
    for (std::size_t s : skip_frames) offs.push_back(s * (SLOTS + 1) * PACKET + 5);
    std::vector<uint8_t> out;
    std::vector<uint8_t> buf(65536, 0);
    uint64_t step = 0;
    auto any_remaining = [&]() {
        for (std::size_t i = 0; i < offs.size(); ++i) if (offs[i] < raw[i].size()) return true;
        return false;
    };
    while (any_remaining()) {
        uint64_t now_ms = step; // Duration::from_micros(step*1000) == step ms
        for (std::size_t c = 0; c < raw.size(); ++c) {
            std::size_t end = std::min<std::size_t>(offs[c] + chunk, raw[c].size());
            if (!(c == 1 && has_drop && drop_at == step)) {
                comb.push(c, raw[c].data() + offs[c], end - offs[c], now_ms);
            }
            offs[c] = end;
        }
        comb.pump();
        while (true) {
            std::size_t n = comb.read(buf.data(), buf.size());
            if (n == 0) break;
            out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(n));
        }
        ++step;
    }
    return {std::move(stream), std::move(out), std::move(comb)};
}

static void test_diagnostic() {
    BondCombiner combiner(2);
    std::vector<uint8_t> input;
    auto add = [&](const std::array<uint8_t, PACKET>& a) { input.insert(input.end(), a.begin(), a.end()); };
    add(header(8, 2, 1, 0));
    std::array<uint8_t, PACKET> slot{}; slot[0] = 0x47;
    for (std::size_t i = 0; i < SLOTS; ++i) add(slot);
    add(header(8, 2, 1, 1));
    add(slot);
    add(header(8, 2, 1, 2));
    combiner.push(0, input.data(), input.size(), 0);
    BondStats stats = combiner.stats();
    CHECK(stats.carriers[0].headers == 3);
    CHECK(stats.carriers[0].complete_frames == 1);
    CHECK(stats.carriers[0].incomplete_frames == 1);
    CHECK(stats.carriers[0].queued_frames == 1);
    CHECK(stats.carriers[1] == CarrierStats{});
    combiner.clear();
    CHECK(combiner.stats().carriers[0] == CarrierStats{});
}

static void test_parses_bs8k() {
    const char* hex = "47002f1bfa86e28001b0e0000bffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff3ffffffe1111111111111111111111111111111111111111111111111111fffffffffffffffffffffffffffffffffffffffffffffffffff07ffe08030140ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff4b9471bc";
    std::vector<uint8_t> p;
    for (std::size_t i = 0; i + 1 < std::strlen(hex); i += 2) {
        unsigned v = 0; CHECK(std::sscanf(hex + i, "%2x", &v) == 1);
        p.push_back(static_cast<uint8_t>(v));
    }
    ExtHeader h;
    CHECK(parse_header(p.data(), p.size(), h));
    CHECK(h.group_id == 8);
    CHECK(h.number_of_carriers == 3);
    CHECK(h.carrier_sequence == 1);
    CHECK(h.number_of_frames == 4);
    CHECK(h.frame_position == 0);
    CHECK(h.tlv_stream == 1);
    for (std::size_t i = 0; i < SLOTS; ++i) CHECK(h.slot_stream[i] == 1);
    CHECK(h.is_multi_carrier());
}

static void test_three_carriers() {
    RunResult r = run({0, 9, 22}, 4096, false, 0);
    CHECK(r.comb.stats().synced);
    CHECK(r.out.size() > r.stream.size() / 3);
    CHECK(r.out.size() >= 64);
    std::size_t at = std::string::npos;
    for (std::size_t i = 0; i + 64 <= r.stream.size(); ++i) {
        if (std::memcmp(r.stream.data() + i, r.out.data(), 64) == 0) { at = i; break; }
    }
    CHECK(at != std::string::npos);
    CHECK(at + r.out.size() <= r.stream.size());
    CHECK(std::memcmp(r.stream.data() + at, r.out.data(), r.out.size()) == 0);
    CHECK(r.comb.stats().tlv_bad == 0);
}

// The first carrier starts last, so the match is not the first candidate of the
// others: every combination has to be tried, for the third carrier too.
static void test_first_carrier_late() {
    RunResult r = run({8, 0, 0}, 4096, false, 0);
    CHECK(r.comb.stats().synced);
    CHECK(r.out.size() > r.stream.size() / 3);
    CHECK(r.comb.stats().tlv_bad == 0);
}

static void test_lost_chunk() {
    RunResult r = run({0, 3, 5}, 4096, true, 100);
    BondStats stats = r.comb.stats();
    CHECK(stats.synced && stats.resyncs >= 1);
    std::size_t q = 0;
    while (q < r.out.size()) {
        CHECK(q + 4 <= r.out.size());
        CHECK(r.out[q] == 0x7f);
        q += 4 + (static_cast<std::size_t>(r.out[q + 2]) << 8) + r.out[q + 3];
    }
    CHECK(q == r.out.size());
    CHECK(r.out.size() > 1000000);
}

static void test_single_carrier() {
    Rng rng(7);
    auto stream = tlv_stream(rng, 600000);
    auto raw = split(divide(stream), 3);
    BondCombiner comb(2);
    std::size_t idx = 0;
    for (std::size_t off = 0; off < raw[0].size(); off += 8192, ++idx) {
        std::size_t n = std::min<std::size_t>(8192, raw[0].size() - off);
        comb.push(0, raw[0].data() + off, n, idx);
        comb.push(1, raw[0].data() + off, n, idx);
        comb.pump();
    }
    CHECK(comb.pending() == 0);
    CHECK(!comb.stats().synced);
}

static void test_find_header() {
    std::vector<uint8_t> data(7, 0);
    for (uint8_t pos = 0; pos < 3; ++pos) {
        auto h = header(8, 3, 2, pos);
        data.insert(data.end(), h.begin(), h.end());
    }
    ExtHeader out;
    CHECK(find_header(data.data(), data.size(), out));
    CHECK(out.group_id == 8 && out.carrier_sequence == 2);
    CHECK(find_last_header(data.data(), data.size(), out));
    CHECK(out.frame_position == 2);
}

static std::array<uint8_t, PACKET> pkt(bool has_pusi, uint8_t ptr, const uint8_t* payload, std::size_t plen) {
    std::array<uint8_t, PACKET> p{}; p[0] = 0x47; p[2] = 0x2d;
    std::size_t off;
    if (has_pusi) { p[1] = 0x40; p[3] = ptr; off = 4; } else off = 3;
    std::copy_n(payload, plen, p.data() + off);
    return p;
}
static std::vector<uint8_t> make_tlv(std::size_t len, uint8_t fill) {
    std::vector<uint8_t> t = {0x7f, 0x03, static_cast<uint8_t>(len >> 8), static_cast<uint8_t>(len)};
    t.insert(t.end(), len, fill); return t;
}

static void test_pointer_184() {
    auto a = make_tlv(364, 0xaa);
    auto b = make_tlv(100, 0xbb);
    auto c = make_tlv(76, 0xcc);
    std::vector<uint8_t> bc = b; bc.insert(bc.end(), c.begin(), c.end());
    auto d = make_tlv(10, 0xdd);
    std::vector<std::array<uint8_t, PACKET>> packets;
    packets.push_back(pkt(true, 0, a.data(), 184));
    packets.push_back(pkt(true, 184, a.data() + 184, a.size() - 184));
    packets.push_back(pkt(true, 0, bc.data(), bc.size()));
    packets.push_back(pkt(true, 0, d.data(), d.size()));
    TlvAssembler asm_; std::vector<uint8_t> out;
    for (auto& p : packets) asm_.feed(p.data(), out);
    std::vector<uint8_t> want = a; want.insert(want.end(), bc.begin(), bc.end());
    CHECK(out == want);
    CHECK(asm_.bad == 0);
}

static void test_pointer_zero() {
    std::vector<std::array<uint8_t, PACKET>> packets;
    for (int i = 0; i < 60; ++i) {
        auto t = make_tlv(180, static_cast<uint8_t>(i));
        packets.push_back(pkt(true, 0, t.data(), t.size()));
    }
    std::vector<const uint8_t*> refs;
    for (auto& p : packets) refs.push_back(p.data());
    auto r = score_links(refs);
    CHECK(r.first == 0 && r.second == 0);
}

int main() {
    struct Case { const char* name; void (*fn)(); };
    const Case cases[] = {
        {"diagnostic_per_carrier", test_diagnostic},
        {"parses_bs8k_header", test_parses_bs8k},
        {"three_carriers_recombine", test_three_carriers},
        {"first_carrier_late", test_first_carrier_late},
        {"lost_chunk_resync", test_lost_chunk},
        {"single_carrier_no_sync", test_single_carrier},
        {"find_header_boundary", test_find_header},
        {"pointer_184", test_pointer_184},
        {"pointer_zero_not_evidence", test_pointer_zero},
    };
    for (const auto& c : cases) { g_test = c.name; c.fn(); }
    std::puts("tsmfbond tests passed");
    return 0;
}
