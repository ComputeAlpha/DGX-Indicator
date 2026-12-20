#include <cstring>
#include <random>
#include <vector>

#include "dgxi_codec.h"
#include "test.h"

using Bytes = std::vector<uint8_t>;

static Bytes cobs(const Bytes& in) {
    Bytes out(in.size() + in.size() / 254 + 2);
    size_t n = dgxi_cobs_encode(in.data(), in.size(), out.data(), out.size());
    out.resize(n);
    return out;
}

TEST(crc16_ccitt_false_check_value) {
    const char* s = "123456789";
    CHECK_EQ(dgxi_crc16(reinterpret_cast<const uint8_t*>(s), 9), 0x29B1);
    CHECK_EQ(dgxi_crc16(nullptr, 0), 0xFFFF);
}

TEST(cobs_canonical_vectors) {
    // Examples from Cheshire & Baker / Wikipedia
    CHECK(cobs({0x00}) == (Bytes{0x01, 0x01}));
    CHECK(cobs({0x00, 0x00}) == (Bytes{0x01, 0x01, 0x01}));
    CHECK(cobs({0x00, 0x11, 0x00}) == (Bytes{0x01, 0x02, 0x11, 0x01}));
    CHECK(cobs({0x11, 0x22, 0x00, 0x33}) == (Bytes{0x03, 0x11, 0x22, 0x02, 0x33}));
    CHECK(cobs({0x11, 0x22, 0x33, 0x44}) == (Bytes{0x05, 0x11, 0x22, 0x33, 0x44}));
    CHECK(cobs({0x11, 0x00, 0x00, 0x00}) == (Bytes{0x02, 0x11, 0x01, 0x01, 0x01}));
    CHECK(cobs({}) == (Bytes{0x01}));

    Bytes in254;
    for (int i = 1; i <= 254; ++i) in254.push_back(static_cast<uint8_t>(i));
    Bytes exp = {0xFF};
    exp.insert(exp.end(), in254.begin(), in254.end());
    CHECK(cobs(in254) == exp);  // no trailing code byte

    Bytes in255 = in254;
    in255.push_back(0xFF);
    exp.push_back(0x02);
    exp.push_back(0xFF);
    CHECK(cobs(in255) == exp);

    Bytes z254 = {0x00};
    z254.insert(z254.end(), in254.begin(), in254.end());
    Bytes ez = {0x01, 0xFF};
    ez.insert(ez.end(), in254.begin(), in254.end());
    CHECK(cobs(z254) == ez);
}

TEST(cobs_roundtrip_random) {
    std::mt19937 rng(1234);
    for (int iter = 0; iter < 2000; ++iter) {
        size_t len = rng() % 1100;
        Bytes in(len);
        int zero_pct = static_cast<int>(rng() % 100);
        for (auto& b : in) b = (static_cast<int>(rng() % 100) < zero_pct) ? 0 : static_cast<uint8_t>(1 + rng() % 255);
        Bytes enc = cobs(in);
        CHECK(!enc.empty());
        CHECK(std::find(enc.begin(), enc.end(), 0) == enc.end());
        CHECK(enc.size() <= len + len / 254 + 1);
        Bytes dec(len + 8);
        int n = dgxi_cobs_decode(enc.data(), enc.size(), dec.data(), dec.size());
        CHECK_EQ(n, static_cast<int>(len));
        dec.resize(static_cast<size_t>(n < 0 ? 0 : n));
        CHECK(dec == in);
    }
}

TEST(cobs_encode_rejects_small_buffer) {
    Bytes in(300, 0x55), out(300);
    CHECK_EQ(dgxi_cobs_encode(in.data(), in.size(), out.data(), out.size()), size_t{0});
}

TEST(cobs_decode_rejects_malformed) {
    uint8_t out[16];
    const uint8_t bad1[] = {0x05, 0x11, 0x22};  // block runs past end
    CHECK_EQ(dgxi_cobs_decode(bad1, sizeof bad1, out, sizeof out), -1);
    const uint8_t bad2[] = {0x02, 0x11, 0x00};  // embedded zero
    CHECK_EQ(dgxi_cobs_decode(bad2, sizeof bad2, out, sizeof out), -1);
    const uint8_t ok[] = {0x03, 0x11, 0x22, 0x02, 0x33};
    CHECK_EQ(dgxi_cobs_decode(ok, sizeof ok, out, 3), -1);  // overflow
}

static int feed(dgxi_decoder_t& d, const Bytes& bytes, std::vector<dgxi_frame_t>& frames,
                std::vector<Bytes>& payloads, int& errors) {
    for (uint8_t b : bytes) {
        dgxi_frame_t f;
        auto r = dgxi_decoder_push(&d, b, &f);
        if (r == DGXI_DEC_FRAME) {
            frames.push_back(f);
            payloads.emplace_back(f.payload, f.payload + f.len);
        } else if (r < 0) {
            ++errors;
        }
    }
    return static_cast<int>(frames.size());
}

TEST(frame_roundtrip_and_resync) {
    Bytes payload = {0x00, 0x01, 0x02, 0x00, 0xFF};
    uint8_t wire[DGXI_MAX_WIRE_FRAME];
    size_t n = dgxi_frame_encode(DGXI_MSG_METRICS, 0x1234, payload.data(), 5, wire, sizeof wire);
    CHECK(n > 0);
    CHECK_EQ(wire[n - 1], 0x00);
    Bytes one(wire, wire + n);

    dgxi_decoder_t d;
    dgxi_decoder_init(&d);
    std::vector<dgxi_frame_t> frames;
    std::vector<Bytes> payloads;
    int errors = 0;

    // garbage + frame + empty delimiters + frame
    Bytes stream = {0x13, 0x37, 0x42};
    stream.insert(stream.end(), one.begin(), one.end());  // garbage merges with first frame -> 1 error
    stream.push_back(0x00);
    stream.push_back(0x00);
    stream.insert(stream.end(), one.begin(), one.end());
    feed(d, stream, frames, payloads, errors);
    CHECK_EQ(errors, 1);
    CHECK_EQ(frames.size(), size_t{1});
    if (!frames.empty()) {
        CHECK_EQ(frames[0].type, DGXI_MSG_METRICS);
        CHECK_EQ(frames[0].seq, 0x1234);
        CHECK(payloads[0] == payload);
    }

    // leading delimiter (what the host sends on open) restores sync
    frames.clear();
    payloads.clear();
    errors = 0;
    Bytes s2 = {0x13, 0x37, 0x00};
    s2.insert(s2.end(), one.begin(), one.end());
    feed(d, s2, frames, payloads, errors);
    CHECK_EQ(errors, 1);
    CHECK_EQ(frames.size(), size_t{1});
}

TEST(frame_detects_corruption) {
    Bytes payload(100, 0xAB);
    uint8_t wire[DGXI_MAX_WIRE_FRAME];
    size_t n = dgxi_frame_encode(DGXI_MSG_METRICS, 1, payload.data(), 100, wire, sizeof wire);
    int caught = 0, tried = 0;
    for (size_t pos = 0; pos + 1 < n; ++pos) {
        Bytes w(wire, wire + n);
        w[pos] ^= 0x10;
        if (w[pos] == 0) continue;  // would split the frame
        ++tried;
        dgxi_decoder_t d;
        dgxi_decoder_init(&d);
        std::vector<dgxi_frame_t> frames;
        std::vector<Bytes> payloads;
        int errors = 0;
        feed(d, w, frames, payloads, errors);
        if (frames.empty()) ++caught;
    }
    CHECK(tried > 100);
    CHECK_EQ(caught, tried);
}

TEST(frame_rejects_wrong_version_and_oversize) {
    uint8_t wire[DGXI_MAX_WIRE_FRAME + 64];
    Bytes big(DGXI_MAX_PAYLOAD + 1, 1);
    CHECK_EQ(dgxi_frame_encode(1, 0, big.data(), static_cast<uint16_t>(big.size()), wire, sizeof wire), size_t{0});
    Bytes max(DGXI_MAX_PAYLOAD, 0);
    size_t n = dgxi_frame_encode(1, 0, max.data(), DGXI_MAX_PAYLOAD, wire, DGXI_MAX_WIRE_FRAME);
    CHECK(n > 0 && n <= DGXI_MAX_WIRE_FRAME);

    // hand-build a version-2 frame
    uint8_t raw[12] = {2, DGXI_MSG_HELLO, 0, 0, 0, 0, 2, 0, 0xAA, 0xBB};
    uint16_t crc = dgxi_crc16(raw, 10);
    raw[10] = static_cast<uint8_t>(crc);
    raw[11] = static_cast<uint8_t>(crc >> 8);
    uint8_t enc[32];
    size_t e = dgxi_cobs_encode(raw, 12, enc, sizeof enc);
    dgxi_decoder_t d;
    dgxi_decoder_init(&d);
    dgxi_frame_t f;
    for (size_t i = 0; i < e; ++i) dgxi_decoder_push(&d, enc[i], &f);
    CHECK_EQ(dgxi_decoder_push(&d, 0, &f), DGXI_DEC_ERR_VERSION);
}

TEST(decoder_overflow_recovers) {
    dgxi_decoder_t d;
    dgxi_decoder_init(&d);
    dgxi_frame_t f;
    for (size_t i = 0; i < DGXI_MAX_COBS_FRAME + 100; ++i) dgxi_decoder_push(&d, 0x41, &f);
    CHECK_EQ(dgxi_decoder_push(&d, 0, &f), DGXI_DEC_ERR_OVERFLOW);
    uint8_t wire[64];
    size_t n = dgxi_frame_encode(DGXI_MSG_GOODBYE, 7, nullptr, 0, wire, sizeof wire);
    dgxi_dec_result_t r = DGXI_DEC_NONE;
    for (size_t i = 0; i < n; ++i) r = dgxi_decoder_push(&d, wire[i], &f);
    CHECK_EQ(r, DGXI_DEC_FRAME);
    CHECK_EQ(f.type, DGXI_MSG_GOODBYE);
    CHECK_EQ(f.len, 0);
}

TEST(section_iterator_bounds) {
    // header announcing 2 sections but only one present -> -1
    uint8_t p[8 + 4 + 2] = {0};
    p[6] = 2;
    p[8] = DGXI_SEC_CPU;
    p[10] = 2;
    dgxi_metrics_hdr_t h;
    dgxi_section_iter_t it;
    CHECK(dgxi_metrics_begin(p, sizeof p, &h, &it));
    dgxi_section_t s;
    CHECK_EQ(dgxi_metrics_next(&it, &s), 1);
    CHECK_EQ(s.len, 2);
    CHECK_EQ(dgxi_metrics_next(&it, &s), -1);
    // section length past end -> -1
    p[6] = 1;
    p[10] = 3;
    CHECK(dgxi_metrics_begin(p, sizeof p, &h, &it));
    CHECK_EQ(dgxi_metrics_next(&it, &s), -1);
    CHECK(!dgxi_metrics_begin(p, 7, &h, &it));
}

TEST(section_copy_append_only_rule) {
    // shorter section than struct -> rest is 0xFF (n/a)
    uint8_t body[4] = {0x10, 0x27, 0x08, 0x00};  // util=10000, cores=8
    dgxi_section_t s{DGXI_SEC_CPU, 0, 4, body};
    dgxi_cpu_t cpu;
    dgxi_section_copy(&s, &cpu, sizeof cpu);
    CHECK_EQ(cpu.util, 10000);
    CHECK_EQ(cpu.core_count, 8);
    CHECK_EQ(cpu.freq_mhz, DGXI_NA_U16);
    // longer section -> extra ignored
    uint8_t big[64];
    std::memset(big, 0x11, sizeof big);
    dgxi_section_t s2{DGXI_SEC_CPU, 0, sizeof big, big};
    dgxi_section_copy(&s2, &cpu, sizeof cpu);
    CHECK_EQ(cpu.util, 0x1111);
}
