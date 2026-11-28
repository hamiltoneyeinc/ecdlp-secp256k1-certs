#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

struct I5 {
    uint64_t w[5];
    static I5 zero() { return {{0, 0, 0, 0, 0}}; }
    static I5 p() { return {{0xFFFFFFFEFFFFFC2FULL, ~0ULL, ~0ULL, ~0ULL, 0ULL}}; }
    inline bool neg() const { return (w[4] >> 63) != 0; }
    inline bool is_zero() const { return (w[0] | w[1] | w[2] | w[3] | w[4]) == 0; }
    inline bool is_pm1() const {
        if (w[0] == 1 && (w[1] | w[2] | w[3] | w[4]) == 0) return true;
        if ((w[0] & w[1] & w[2] & w[3] & w[4]) == ~0ULL) return true;
        return false;
    }
    inline bool bit(int i) const { return (w[i >> 6] >> (i & 63)) & 1; }
    inline I5 add(const I5& b) const {
        I5 r;
        unsigned __int128 c = 0;
        for (int i = 0; i < 5; ++i) {
            c += (unsigned __int128)w[i] + b.w[i];
            r.w[i] = (uint64_t)c;
            c >>= 64;
        }
        return r;
    }
    inline I5 sub(const I5& b) const {
        I5 r;
        unsigned __int128 borrow = 0;
        for (int i = 0; i < 5; ++i) {
            unsigned __int128 a = w[i];
            unsigned __int128 subtrahend = (unsigned __int128)b.w[i] + borrow;
            r.w[i] = (uint64_t)(a - subtrahend);
            borrow = (a < subtrahend) ? 1 : 0;
        }
        return r;
    }
    inline I5 sar1() const {
        I5 r;
        r.w[0] = (w[0] >> 1) | (w[1] << 63);
        r.w[1] = (w[1] >> 1) | (w[2] << 63);
        r.w[2] = (w[2] >> 1) | (w[3] << 63);
        r.w[3] = (w[3] >> 1) | (w[4] << 63);
        r.w[4] = (uint64_t)((int64_t)w[4] >> 1);
        return r;
    }
    inline I5 sar(int k) const {
        if (k == 1) return sar1();
        I5 r;
        int sh = k & 63;
        int ws = k >> 6;
        uint64_t fill = neg() ? ~0ULL : 0ULL;
        for (int i = 0; i < 5; ++i) {
            uint64_t lo = (i + ws < 5) ? w[i + ws] : fill;
            uint64_t hi = (i + ws + 1 < 5) ? w[i + ws + 1] : fill;
            r.w[i] = (sh == 0) ? lo : ((lo >> sh) | (hi << (64 - sh)));
        }
        return r;
    }
    inline int ctz() const {
        for (int i = 0; i < 5; ++i) {
            if (w[i] != 0) return 64 * i + __builtin_ctzll(w[i]);
        }
        return 99;
    }
    // Minimum two's-complement signed bit width (fits in [-2^(k-1), 2^(k-1)-1])
    inline int sbits() const {
        uint64_t m = neg() ? ~0ULL : 0ULL;
        for (int i = 4; i >= 0; --i) {
            uint64_t v = w[i] ^ m;
            if (v != 0) {
                int top = 63 - __builtin_clzll(v);
                return 64 * i + top + 2; // top magnitude bit + sign bit
            }
        }
        return 1; // 0 or -1
    }
    // Bits [h, h + l) of ones'-complement magnitude (matches a2_ref::I5::winv)
    inline uint32_t winv(int h, int l) const {
        uint64_t m = neg() ? ~0ULL : 0ULL;
        int wi = h >> 6;
        int bi = h & 63;
        uint64_t lo = (wi < 5) ? (w[wi] ^ m) : 0ULL;
        uint64_t hi = (wi + 1 < 5) ? (w[wi + 1] ^ m) : 0ULL;
        uint64_t chunk = (bi == 0) ? lo : ((lo >> bi) | (hi << (64 - bi)));
        uint64_t mask = (l >= 32) ? 0xFFFFFFFFULL : ((1ULL << l) - 1ULL);
        return (uint32_t)(chunk & mask);
    }
};

struct Rng {
    uint64_t s[4];
    static inline uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    static inline uint64_t splitmix64(uint64_t& x) {
        uint64_t z = (x += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    explicit Rng(uint64_t seed) {
        for (int i = 0; i < 4; ++i) s[i] = splitmix64(seed);
    }
    inline uint64_t next() {
        uint64_t res = rotl(s[0] + s[3], 23) + s[0];
        uint64_t t = s[1] << 17;
        s[2] ^= s[0];
        s[3] ^= s[1];
        s[1] ^= s[2];
        s[0] ^= s[3];
        s[2] ^= t;
        s[3] = rotl(s[3], 45);
        return res;
    }
    // Uniform d in [1, p)
    inline I5 rand_d() {
        const I5 pp = I5::p();
        while (true) {
            I5 d = {{next(), next(), next(), next(), 0ULL}};
            if ((d.w[0] | d.w[1] | d.w[2] | d.w[3]) == 0) continue;
            bool lt = false;
            for (int i = 3; i >= 0; --i) {
                if (d.w[i] != pp.w[i]) { lt = d.w[i] < pp.w[i]; break; }
            }
            if (lt) return d;
        }
    }
};

// Exact Q62 spent predicate inside a 6-tick block (matches q62_record.rs Q62_SP_REG / Q62_SP_B0)
// Outside Q62 blocks (s > q62_hi), falls back to K223 pair matching (0,1),(2,4),(3,5).
static constexpr int K223_PARTNER[6] = {1, 0, 4, 5, 2, 3};

inline bool is_spent(int t, int q62_lo, int q62_hi, const uint8_t blk[6], int lastn, int R) {
    if (t == 0 || t + lastn >= R) return true; // not an A tick -> cap=3
    int s = 6 * (t / 6);
    int i = t % 6;
    if (s >= q62_lo && s <= q62_hi) {
        if (s == 0) {
            if (i <= 2) return false;
            if (i == 3) return (blk[1] & blk[2]) != 0;
            if (i == 4) return (blk[1] + blk[2] + blk[3]) >= 2;
            // i == 5
            return ((blk[1] + blk[2] + blk[3] + blk[4]) >= 2) && !(blk[2] && blk[4]);
        } else {
            if (i <= 1) return false;
            if (i == 2) return (blk[0] & blk[1]) != 0;
            if (i == 3) return (blk[0] + blk[1] + blk[2]) >= 2;
            if (i == 4) return (blk[0] + blk[1] + blk[2] + blk[3]) >= 2;
            // i == 5
            return ((blk[0] + blk[1] + blk[2] + blk[3] + blk[4]) >= 2) && !(blk[2] && blk[4]);
        }
    } else {
        int p = s + K223_PARTNER[i];
        bool other_a = (p >= 1 && p + lastn < R);
        if (p < t && other_a) return blk[K223_PARTNER[i]] != 0;
        return false;
    }
}

struct Config {
    int R;
    int lastn;
    int q62_lo;
    int q62_hi;
    std::vector<int> lwin;
    std::vector<int> anch;
};

struct Hist {
    static constexpr int MAXR = 165;
    static constexpr int MAXW = 264;
    // counts[t][col][w]: col 0=W, 1=n0, 2=n1, 3=n2, 4=nb
    uint64_t counts[MAXR][5][MAXW];
    uint64_t park_tick[MAXR + 1];
    uint64_t unparked_at_Rm1;
    Hist() { std::memset(this, 0, sizeof(*this)); }
};

void run_census(const Config& cfg, uint64_t n_walks, int n_threads, uint64_t base_seed, Hist& out) {
    std::vector<Hist> local(n_threads);
    std::vector<std::thread> threads;
    const I5 pp = I5::p();
    for (int tid = 0; tid < n_threads; ++tid) {
        threads.emplace_back([&, tid]() {
            Rng rng(base_seed + 0x9e3779b97f4a7c15ULL * (tid + 1));
            uint64_t count = n_walks / n_threads + ((uint64_t)tid < (n_walks % n_threads) ? 1 : 0);
            Hist& h = local[tid];
            const int R = cfg.R;
            for (uint64_t w = 0; w < count; ++w) {
                I5 d = rng.rand_d();
                I5 r0 = (d.w[0] & 1) ? d : d.sub(pp);
                I5 x = r0.bit(1) ? r0.add(pp) : r0.sub(pp);
                I5 rr[2] = {r0, x.sar1()};
                uint8_t blk[6] = {0, 0, 0, 0, 0, 0};
                int parked_at = R;
                for (int t = 0; t < R; ++t) {
                    if (t % 6 == 0) std::memset(blk, 0, 6);
                    int a = t & 1;
                    bool last = (t == R - 1);
                    I5 b = rr[1 - a];
                    I5 tk = rr[a];
                    int wb = b.sbits();
                    int wt = tk.sbits();
                    int W_req = std::max(wt, wb);
                    h.counts[t][0][std::min(W_req, Hist::MAXW - 1)]++;

                    int n0_req = W_req, n1_req = W_req, n2_req = W_req, nb_req = 1;
                    bool added = false, flipped = false;
                    bool bn = b.neg();
                    bool s_forced[2] = {false, false};
                    if (!last) {
                        for (int i = 0; i < 2; ++i) {
                            bool s = tk.bit(1) == b.bit(1);
                            s_forced[i] = s;
                            I5 xx = s ? tk.add(b) : tk.sub(b);
                            int req = std::max({tk.sbits(), wb, xx.sbits()});
                            if (i == 0) n0_req = req; else n1_req = req;
                            bool tn = tk.neg();
                            bool ad = (tn == (bn ^ !s));
                            I5 tnew = xx.sar1();
                            bool fl = !ad && (tnew.neg() != tn);
                            if (i == 1) { added = ad; flipped = fl; }
                            tk = tnew;
                        }
                    } else {
                        n0_req = 3; n1_req = 3;
                    }

                    bool sd = tk.bit(1) != b.bit(1);
                    I5 xd = sd ? tk.add(b) : tk.sub(b);
                    I5 xf = sd ? tk.sub(b) : tk.add(b);
                    bool z = xd.is_zero();
                    int v = z ? 99 : xd.ctz();
                    bool e_eq;
                    if (t == 0) {
                        // Match released circuit leapfrog.rs::t0_m_on (T0_KH=12 top bits of |R1| ones' complement).
                        bool s0 = !s_forced[0], s1 = !s_forced[1];
                        uint32_t v12 = b.winv(244, 12);
                        uint32_t c12 = s0 ? 0x555U : 0x333U;
                        bool mh = (!s1) && (v12 > c12);
                        e_eq = !z && (mh == sd);
                    } else {
                        e_eq = !z && (tk.neg() == (bn ^ !sd));
                    }

                    int cap = (t == 0 || last || t + cfg.lastn >= R) ? 3 : 5;
                    if (cap > 3 && is_spent(t, cfg.q62_lo, cfg.q62_hi, blk, cfg.lastn, R)) cap = 3;

                    int L = cfg.lwin[t];
                    int anc = cfg.anch[t];
                    int hh = std::max(0, anc - (L - 2));
                    uint32_t wa = tk.winv(hh, L);
                    uint32_t wb_w = b.winv(hh, L);

                    bool deep = false;
                    if (v <= cap + 1) {
                        if (last) {
                            deep = !(e_eq && v == 2) || (wa > (wb_w << 2));
                        } else if (t == 0) {
                            deep = !(e_eq && v == 2);
                        } else if (!e_eq) {
                            deep = true;
                        } else {
                            if (v == 2) deep = (wa > (wb_w << 1)) || flipped;
                            else if (v == 3) deep = (wa > (wb_w << 1)) || !added;
                            else deep = true;
                        }
                    }
                    if (deep && v - 1 >= 4) blk[t % 6] = 1;

                    I5 chosen = deep ? xd : xf;
                    n2_req = std::max({tk.sbits(), wb, chosen.sbits()});
                    I5 halved = chosen.sar1();
                    nb_req = halved.sbits();
                    h.counts[t][1][std::min(n0_req, Hist::MAXW - 1)]++;
                    h.counts[t][2][std::min(n1_req, Hist::MAXW - 1)]++;
                    h.counts[t][3][std::min(n2_req, Hist::MAXW - 1)]++;
                    h.counts[t][4][std::min(nb_req, Hist::MAXW - 1)]++;

                    rr[a] = deep ? xd.sar(v) : halved;
                    if (parked_at == R && rr[0].is_pm1() && rr[1].is_pm1()) parked_at = t;
                }
                h.park_tick[parked_at]++;
                if (!(rr[0].is_pm1() && rr[1].is_pm1())) h.unparked_at_Rm1++;
            }
        });
    }
    for (auto& th : threads) th.join();
    for (int tid = 0; tid < n_threads; ++tid) {
        for (int t = 0; t < cfg.R; ++t)
            for (int c = 0; c < 5; ++c)
                for (int w = 0; w < Hist::MAXW; ++w)
                    out.counts[t][c][w] += local[tid].counts[t][c][w];
        for (int t = 0; t <= cfg.R; ++t) out.park_tick[t] += local[tid].park_tick[t];
        out.unparked_at_Rm1 += local[tid].unparked_at_Rm1;
    }
}

struct Table {
    std::vector<std::array<int, 5>> rows;
    std::vector<int> anch;
};

void validate_table(const Config& cfg, const Table& tab, uint64_t n_walks, int n_threads, uint64_t base_seed,
                    uint64_t& out_ovf, uint64_t& out_unpark, std::vector<uint64_t>& ovf_by_tick) {
    ovf_by_tick.assign(cfg.R, 0);
    std::atomic<uint64_t> tot_ovf{0}, tot_unpark{0};
    std::vector<std::vector<uint64_t>> loc_tick(n_threads, std::vector<uint64_t>(cfg.R, 0));
    std::vector<std::thread> threads;
    const I5 pp = I5::p();
    for (int tid = 0; tid < n_threads; ++tid) {
        threads.emplace_back([&, tid]() {
            Rng rng(base_seed + 0x517cc1b727220a95ULL * (tid + 1));
            uint64_t count = n_walks / n_threads + ((uint64_t)tid < (n_walks % n_threads) ? 1 : 0);
            uint64_t ov = 0, up = 0;
            const int R = cfg.R;
            for (uint64_t w = 0; w < count; ++w) {
                I5 d = rng.rand_d();
                I5 r0 = (d.w[0] & 1) ? d : d.sub(pp);
                I5 x = r0.bit(1) ? r0.add(pp) : r0.sub(pp);
                I5 rr[2] = {r0, x.sar1()};
                uint8_t blk[6] = {0, 0, 0, 0, 0, 0};
                bool fail = false;
                for (int t = 0; t < R; ++t) {
                    if (t % 6 == 0) std::memset(blk, 0, 6);
                    int a = t & 1;
                    bool last = (t == R - 1);
                    I5 b = rr[1 - a];
                    I5 tk = rr[a];
                    auto st = tab.rows[t];
                    int W = st[0], n0 = st[1], n1 = st[2], n2 = st[3], nb = st[4];
                    int wb = b.sbits();
                    if (tk.sbits() > W || wb > W) { if (!fail) { fail = true; loc_tick[tid][t]++; } }
                    bool added = false, flipped = false;
                    bool bn = b.neg();
                    bool s_forced[2] = {false, false};
                    if (!last) {
                        for (int i = 0; i < 2; ++i) {
                            bool s = tk.bit(1) == b.bit(1);
                            s_forced[i] = s;
                            I5 xx = s ? tk.add(b) : tk.sub(b);
                            int lim = (i == 0) ? n0 : n1;
                            if (tk.sbits() > lim || wb > lim || xx.sbits() > lim) {
                                if (!fail) { fail = true; loc_tick[tid][t]++; }
                            }
                            bool tn = tk.neg();
                            bool ad = (tn == (bn ^ !s));
                            I5 tnew = xx.sar1();
                            bool fl = !ad && (tnew.neg() != tn);
                            if (i == 1) { added = ad; flipped = fl; }
                            tk = tnew;
                        }
                    }
                    bool sd = tk.bit(1) != b.bit(1);
                    I5 xd = sd ? tk.add(b) : tk.sub(b);
                    I5 xf = sd ? tk.sub(b) : tk.add(b);
                    bool z = xd.is_zero();
                    int v = z ? 99 : xd.ctz();
                    bool e_eq;
                    if (t == 0) {
                        // Match released circuit leapfrog.rs::t0_m_on (T0_KH=12 top bits of |R1| ones' complement).
                        bool s0 = !s_forced[0], s1 = !s_forced[1];
                        uint32_t v12 = b.winv(244, 12);
                        uint32_t c12 = s0 ? 0x555U : 0x333U;
                        bool mh = (!s1) && (v12 > c12);
                        e_eq = !z && (mh == sd);
                    } else {
                        e_eq = !z && (tk.neg() == (bn ^ !sd));
                    }
                    int cap = (t == 0 || last || t + cfg.lastn >= R) ? 3 : 5;
                    if (cap > 3 && is_spent(t, cfg.q62_lo, cfg.q62_hi, blk, cfg.lastn, R)) cap = 3;
                    int L = cfg.lwin[t];
                    int anc = tab.anch[t];
                    int hh = std::max(0, anc - (L - 2));
                    uint32_t wa = tk.winv(hh, L);
                    uint32_t wb_w = b.winv(hh, L);
                    bool deep = false;
                    if (v <= cap + 1) {
                        if (last) deep = !(e_eq && v == 2) || (wa > (wb_w << 2));
                        else if (t == 0) deep = !(e_eq && v == 2);
                        else if (!e_eq) deep = true;
                        else {
                            if (v == 2) deep = (wa > (wb_w << 1)) || flipped;
                            else if (v == 3) deep = (wa > (wb_w << 1)) || !added;
                            else deep = true;
                        }
                    }
                    if (deep && v - 1 >= 4) blk[t % 6] = 1;
                    I5 chosen = deep ? xd : xf;
                    I5 halved = chosen.sar1();
                    if (tk.sbits() > n2 || wb > n2 || chosen.sbits() > n2 || halved.sbits() > nb) {
                        if (!fail) { fail = true; loc_tick[tid][t]++; }
                    }
                    rr[a] = deep ? xd.sar(v) : halved;
                }
                if (fail) ov++;
                if (!(rr[0].is_pm1() && rr[1].is_pm1())) up++;
            }
            tot_ovf += ov;
            tot_unpark += up;
        });
    }
    for (auto& th : threads) th.join();
    out_ovf = tot_ovf.load();
    out_unpark = tot_unpark.load();
    for (int tid = 0; tid < n_threads; ++tid)
        for (int t = 0; t < cfg.R; ++t) ovf_by_tick[t] += loc_tick[tid][t];
}

int max_seen(const uint64_t hist[Hist::MAXW]) {
    for (int w = Hist::MAXW - 1; w >= 1; --w) if (hist[w] > 0) return w;
    return 1;
}

// Verify that divide (q62_lo=0) and multiply (q62_lo=36) schedules genuinely diverge on d=2 at tick 7.
static bool check_schedule_divergence(const Table& tab, int q62_hi) {
    const I5 pp = I5::p();
    int R = (int)tab.rows.size();
    std::vector<int> lwin(R, 22);
    for (int t = 1; t < 4 && t < R; ++t) lwin[t] = 13;
    for (int t = 4; t < 9 && t < R; ++t) lwin[t] = 17;
    auto run_to_tick7 = [&](int q62_lo) -> int {
        I5 d = {{2, 0, 0, 0, 0}};
        I5 r0 = (d.w[0] & 1) ? d : d.sub(pp);
        I5 x = r0.bit(1) ? r0.add(pp) : r0.sub(pp);
        I5 rr[2] = {r0, x.sar1()};
        uint8_t blk[6] = {0, 0, 0, 0, 0, 0};
        for (int t = 0; t <= 7; ++t) {
            if (t % 6 == 0) std::memset(blk, 0, 6);
            int a = t & 1;
            I5 b = rr[1 - a], tk = rr[a];
            bool added = false, flipped = false, bn = b.neg();
            bool s_forced[2] = {false, false};
            for (int i = 0; i < 2; ++i) {
                bool s = tk.bit(1) == b.bit(1);
                s_forced[i] = s;
                I5 xx = s ? tk.add(b) : tk.sub(b);
                bool tn = tk.neg();
                bool ad = (tn == (bn ^ !s));
                I5 tnew = xx.sar1();
                bool fl = !ad && (tnew.neg() != tn);
                if (i == 1) { added = ad; flipped = fl; }
                tk = tnew;
            }
            bool sd = tk.bit(1) != b.bit(1);
            I5 xd = sd ? tk.add(b) : tk.sub(b);
            I5 xf = sd ? tk.sub(b) : tk.add(b);
            bool z = xd.is_zero();
            int v = z ? 99 : xd.ctz();
            bool e_eq;
            if (t == 0) {
                bool s0 = !s_forced[0], s1 = !s_forced[1];
                uint32_t v12 = b.winv(244, 12);
                uint32_t c12 = s0 ? 0x555U : 0x333U;
                bool mh = (!s1) && (v12 > c12);
                e_eq = !z && (mh == sd);
            } else {
                e_eq = !z && (tk.neg() == (bn ^ !sd));
            }
            int cap = (t == 0 || t + 3 >= R) ? 3 : 5;
            if (cap > 3 && is_spent(t, q62_lo, q62_hi, blk, 3, R)) cap = 3;
            int L = lwin[t], anc = tab.anch[t];
            int hh = std::max(0, anc - (L - 2));
            uint32_t wa = tk.winv(hh, L), wb_w = b.winv(hh, L);
            bool deep = false;
            if (v <= cap + 1) {
                if (t == 0) deep = !(e_eq && v == 2);
                else if (!e_eq) deep = true;
                else if (v == 2) deep = (wa > (wb_w << 1)) || flipped;
                else if (v == 3) deep = (wa > (wb_w << 1)) || !added;
                else deep = true;
            }
            if (t == 7) return deep ? v : 1;
            if (deep && v - 1 >= 4) blk[t % 6] = 1;
            rr[a] = deep ? xd.sar(v) : xf.sar1();
        }
        return -1;
    };
    int s_div = run_to_tick7(0);
    int s_mul = run_to_tick7(36);
    printf("SCHEDULE REGRESSION (d=2, tick 7): div_shift=%d mul_shift=%d (diverge=%s)\n",
           s_div, s_mul, (s_div != s_mul) ? "YES" : "NO");

    // Tick-0 12-bit t0_m_on witness regression: on thread 0 of the DIV (0xCAFEBABE20261128) walk 17,316
    // and MUL (0xDEADBEEF20261128) walk 55,335 (1-indexed), exact rail signs yield shift=2 whereas the
    // released circuit's 12-bit source-rail compare (leapfrog.rs::t0_m_on) yields shift=1.
    auto eval_t0 = [&](uint64_t base_seed, uint64_t walk_1idx, int& out_exact, int& out_circ) {
        Rng rng(base_seed + 0x517cc1b727220a95ULL * 1ULL);
        I5 d = I5::zero();
        for (uint64_t w = 0; w < walk_1idx; ++w) d = rng.rand_d();
        I5 r0 = (d.w[0] & 1) ? d : d.sub(pp);
        I5 x = r0.bit(1) ? r0.add(pp) : r0.sub(pp);
        I5 tk = r0, b = x.sar1();
        bool bn = b.neg();
        bool sf[2] = {false, false};
        for (int i = 0; i < 2; ++i) {
            bool s = tk.bit(1) == b.bit(1);
            sf[i] = s;
            tk = (s ? tk.add(b) : tk.sub(b)).sar1();
        }
        bool sd = tk.bit(1) != b.bit(1);
        I5 xd = sd ? tk.add(b) : tk.sub(b);
        bool z = xd.is_zero();
        int v = z ? 99 : xd.ctz();
        bool eq_exact = !z && (tk.neg() == (bn ^ !sd));
        bool s0 = !sf[0], s1 = !sf[1];
        bool mh = (!s1) && (b.winv(244, 12) > (s0 ? 0x555U : 0x333U));
        bool eq_circ = !z && (mh == sd);
        bool deep_exact = (v <= 4) && !(eq_exact && v == 2);
        bool deep_circ = (v <= 4) && !(eq_circ && v == 2);
        out_exact = deep_exact ? v : 1;
        out_circ = deep_circ ? v : 1;
    };
    int d_ex = 0, d_ci = 0, m_ex = 0, m_ci = 0;
    eval_t0(0xCAFEBABE20261128ULL, 17316ULL, d_ex, d_ci);
    eval_t0(0xDEADBEEF20261128ULL, 55335ULL, m_ex, m_ci);
    printf("T0_12BIT REGRESSION: DIV#17316 exact=%d circuit=%d; MUL#55335 exact=%d circuit=%d (match=%s)\n",
           d_ex, d_ci, m_ex, m_ci, (d_ex == 2 && d_ci == 1 && m_ex == 2 && m_ci == 1) ? "YES" : "NO");
    return (s_div != s_mul) && (d_ex == 2 && d_ci == 1 && m_ex == 2 && m_ci == 1);
}

static bool load_existing_table(const std::string& steps_path, const std::string& anch_path, Table& tab) {
    std::ifstream fs(steps_path);
    if (!fs) return false;
    tab.rows.clear();
    std::string line;
    while (std::getline(fs, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::array<int, 5> r{};
        if (iss >> r[0] >> r[1] >> r[2] >> r[3] >> r[4]) tab.rows.push_back(r);
    }
    std::ifstream fa(anch_path);
    if (!fa) return false;
    tab.anch.clear();
    std::string tok;
    while (std::getline(fa, tok, ',')) {
        if (!tok.empty()) tab.anch.push_back(std::stoi(tok));
    }
    if (tab.anch.size() > tab.rows.size()) tab.anch.resize(tab.rows.size());
    return !tab.rows.empty() && tab.anch.size() == tab.rows.size();
}

int main(int argc, char** argv) {
    if (argc >= 2 && std::string(argv[1]) == "--verify-existing") {
        uint64_t n_val = (argc > 2) ? std::stoull(argv[2]) : 100000000ULL;
        int n_threads = (argc > 3) ? std::stoi(argv[3]) : 8;
        Table tab;
        std::string sp = (argc > 4) ? argv[4] : "patches/new_files/leapfrog_data/a2_hard_steps.txt";
        std::string ap = (argc > 5) ? argv[5] : "patches/new_files/leapfrog_data/a2_hard_anch.txt";
        if (!load_existing_table(sp, ap, tab)) {
            fprintf(stderr, "failed to load %s / %s\n", sp.c_str(), ap.c_str());
            return 2;
        }
        int R_chosen = (int)tab.rows.size();
        int q62_hi = 6 * ((R_chosen - 3 - 6) / 6);
        if (!check_schedule_divergence(tab, q62_hi)) {
            fprintf(stderr, "ERROR: schedule regression d=2 did not diverge!\n");
            return 1;
        }
        int exit_rc = 0;
        for (int q62_lo : {0, 36}) {
            Config fcfg;
            fcfg.R = R_chosen;
            fcfg.lastn = 3;
            fcfg.q62_lo = q62_lo;
            fcfg.q62_hi = q62_hi;
            fcfg.lwin.assign(R_chosen, 22);
            for (int t = 1; t < 4; ++t) fcfg.lwin[t] = 13;
            for (int t = 4; t < 9; ++t) fcfg.lwin[t] = 17;
            fcfg.anch = tab.anch;
            uint64_t ovf = 0, unpark = 0;
            std::vector<uint64_t> ovf_t;
            uint64_t seed = (q62_lo == 0) ? 0xCAFEBABE20261128ULL : 0xDEADBEEF20261128ULL;
            validate_table(fcfg, tab, n_val, n_threads, seed, ovf, unpark, ovf_t);
            printf("HOLDOUT SCHEDULE q62_lo=%d..%d (%s, %llu walks): overflows=%llu unparked=%llu\n",
                   q62_lo, q62_hi, q62_lo == 0 ? "Q62_DIV" : "Q62_MUL",
                   (unsigned long long)n_val, (unsigned long long)ovf, (unsigned long long)unpark);
            for (int t = 0; t < R_chosen; ++t) {
                if (ovf_t[t] > 0) printf("  ovf tick %d: %llu\n", t, (unsigned long long)ovf_t[t]);
            }
            if (ovf != 0 || unpark != 0) exit_rc = 1;
        }
        return exit_rc;
    }
    int n_threads = 8;
    uint64_t n_train = 50000000ULL;
    uint64_t n_val = 100000000ULL;
    int margin = 4;
    if (argc >= 2) n_train = std::strtoull(argv[1], nullptr, 10);
    if (argc >= 3) n_val = std::strtoull(argv[2], nullptr, 10);
    if (argc >= 4) margin = std::atoi(argv[3]);
    if (argc >= 5) n_threads = std::atoi(argv[4]);

    // Step 1: pilot census up to R_max = 160 to find exact low-error R (0 unparked in 50M walks)
    int R_pilot = 156;
    Config cfg;
    cfg.R = R_pilot;
    cfg.lastn = 3;
    cfg.q62_lo = 0;
    cfg.q62_hi = 132; // up to tick 137
    cfg.lwin.assign(R_pilot, 22);
    for (int t = 1; t < 4; ++t) cfg.lwin[t] = 13;
    for (int t = 4; t < 9; ++t) cfg.lwin[t] = 17;
    cfg.anch.resize(R_pilot);
    // Initial anchor estimate (~2.08 bits/tick slope)
    for (int t = 0; t < R_pilot; ++t) {
        cfg.anch[t] = std::max(3, 255 - (int)(2.08 * t));
    }

    // Quick 2M pass to refine anchors
    {
        Hist h0;
        run_census(cfg, 2000000ULL, n_threads, 0x12345678ULL, h0);
        for (int t = 0; t < R_pilot; ++t) {
            int n2m = std::min(258, max_seen(h0.counts[t][3]) + margin);
            cfg.anch[t] = std::max(3, n2m - 3);
        }
    }

    // Full training census
    printf("Running %llu training walks (R_pilot=%d, threads=%d)...\n",
           (unsigned long long)n_train, R_pilot, n_threads);
    fflush(stdout);
    Hist h;
    run_census(cfg, n_train, n_threads, 0x20261128A201ULL, h);

    // Print parking tail
    uint64_t cum_unpark = n_train;
    int R_chosen = R_pilot;
    for (int t = 0; t < R_pilot; ++t) {
        cum_unpark -= h.park_tick[t];
        if (t >= 120 && t <= 155) {
            printf("  park_tail t=%3d unparked=%llu (%.3e)\n", t, (unsigned long long)cum_unpark, (double)cum_unpark / n_train);
        }
        if (cum_unpark == 0 && R_chosen == R_pilot) {
            // +1 extra full tick beyond 0/50M park (R-2 already 0/50M unparked; tighter than @gnuchev's 1/110M at R-2)
            R_chosen = std::min(R_pilot, t + 2);
        }
    }
    // Make R_chosen comfortable so q62_hi aligns nicely (R - lastn - 1 is last A tick)
    printf("Selected R_chosen=%d (0 unparked in %llu walks at t=%d)\n",
           R_chosen, (unsigned long long)n_train, R_chosen - 1);

    // Build fitted table for R_chosen
    Table tab;
    tab.rows.resize(R_chosen);
    tab.anch.resize(R_chosen);
    int prev_W = 257;
    for (int t = 0; t < R_chosen; ++t) {
        int mW = max_seen(h.counts[t][0]);
        int mn0 = max_seen(h.counts[t][1]);
        int mn1 = max_seen(h.counts[t][2]);
        int mn2 = max_seen(h.counts[t][3]);
        int mnb = max_seen(h.counts[t][4]);
        int W, n0, n1, n2, nb;
        if (t <= 5) {
            // Keep ticks 0..5 at full width 257 258 258 258 257 (enables r134_f4_early on ticks 1..4 and prevents tick 5 ovf!)
            W = 257; n0 = 258; n1 = 258; n2 = 258; nb = 257;
        } else if (t < R_chosen - 1) {
            // Enforce W == n0, n1 == n0 - 1 (for r123_f4 / r134_f4_div!), n2 <= n1, nb <= n2
            int req0 = std::max({mW, mn0, mn1 + 1, mn2 + 2, mnb + 3}) + margin;
            W = std::min(257, std::max(8, req0));
            if (W > prev_W) W = prev_W; // monotone non-increasing after tick 5
            n0 = W;
            n1 = std::max(7, n0 - 1);
            n2 = std::max(6, n1 - 1);
            nb = std::max(5, n2 - 1);
            // Make sure every column actually covers max_seen + margin
            while (n0 < std::min(258, mn0 + margin)) n0++;
            while (n1 < std::min(258, mn1 + margin)) n1++;
            while (n2 < std::min(258, mn2 + margin)) n2++;
            while (nb < std::min(257, mnb + margin)) nb++;
            if (n0 > W) W = std::min(257, n0);
            if (n0 < n1 + 1 && n0 < 257) { n0 = n1 + 1; W = std::max(W, n0); }
        } else {
            // Final tick R-1: tail_forced = 0
            W = std::min(257, std::max(6, mW + margin));
            n0 = 3; n1 = 3;
            n2 = std::min(258, std::max(W, mn2 + margin));
            nb = std::min(257, std::max(5, mnb + margin));
        }
        prev_W = W;
        tab.rows[t] = {W, n0, n1, n2, nb};
        tab.anch[t] = std::max(3, n2 - 3);
    }
    // Ensure W(t+2) >= nb(t) is NOT required (nb is pre-barrel, after barrel width <= nb);
    // check W(t) covers max_seen(t)+margin and monotone!

    // Set final config for R_chosen
    int q62_hi = 6 * ((R_chosen - cfg.lastn - 6) / 6);
    Config fcfg;
    fcfg.R = R_chosen;
    fcfg.lastn = 3;
    fcfg.q62_lo = 0;
    fcfg.q62_hi = q62_hi;
    fcfg.lwin.assign(R_chosen, 22);
    for (int t = 1; t < 4; ++t) fcfg.lwin[t] = 13;
    for (int t = 4; t < 9; ++t) fcfg.lwin[t] = 17;
    fcfg.anch = tab.anch;

    printf("Validating fitted table (R=%d, q62_hi=%d, margin=%d) on %llu independent holdout walks...\n",
           R_chosen, q62_hi, margin, (unsigned long long)n_val);
    fflush(stdout);
    uint64_t ovf = 0, unpark = 0;
    std::vector<uint64_t> ovf_t;
    validate_table(fcfg, tab, n_val, n_threads, 0xCAFEBABE20261128ULL, ovf, unpark, ovf_t);
    printf("HOLDOUT RESULT (%llu walks): overflows=%llu unparked=%llu\n",
           (unsigned long long)n_val, (unsigned long long)ovf, (unsigned long long)unpark);
    for (int t = 0; t < R_chosen; ++t) {
        if (ovf_t[t] > 0) printf("  ovf tick %d: %llu\n", t, (unsigned long long)ovf_t[t]);
    }

    // Write output files
    const std::string out_dir = (argc >= 6) ? argv[5] : ".";
    std::ofstream fs(out_dir + "/a2_hard_steps.txt");
    fs << "# a2_walk_census: R=" << R_chosen << " train=" << n_train << " val=" << n_val
       << " margin=" << margin << " q62_hi=" << q62_hi
       << " val_ovf=" << ovf << " val_unpark=" << unpark << "\n";
    for (int t = 0; t < R_chosen; ++t) {
        auto& r = tab.rows[t];
        fs << r[0] << " " << r[1] << " " << r[2] << " " << r[3] << " " << r[4] << "\n";
    }
    fs.close();

    std::ofstream fa(out_dir + "/a2_hard_anch.txt");
    for (int t = 0; t < R_chosen + 12; ++t) {
        if (t > 0) fa << ",";
        fa << (t < R_chosen ? tab.anch[t] : 3);
    }
    fa << "\n";
    fa.close();
    printf("Wrote a2_hard_steps.txt (%d rows) and a2_hard_anch.txt (q62_hi=%d)\n", R_chosen, q62_hi);
    return 0;
}
