#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace std;
typedef unsigned __int128 u128;
typedef array<uint64_t, 4> U;
typedef vector<uint8_t> Bytes;
static const uint64_t M = ~0ULL;

// ---------------- SHAKE256 ----------------
static const uint64_t RC[24] = {
    0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808AULL, 0x8000000080008000ULL,
    0x000000000000808BULL, 0x0000000080000001ULL, 0x8000000080008081ULL, 0x8000000000008009ULL,
    0x000000000000008AULL, 0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000AULL,
    0x000000008000808BULL, 0x800000000000008BULL, 0x8000000000008089ULL, 0x8000000000008003ULL,
    0x8000000000008002ULL, 0x8000000000000080ULL, 0x000000000000800AULL, 0x800000008000000AULL,
    0x8000000080008081ULL, 0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL};
static const int RO[25] = {0, 1, 62, 28, 27, 36, 44, 6, 55, 20, 3, 10, 43, 25, 39, 41, 45, 15, 21, 8, 18, 2, 61, 56, 14};
static inline uint64_t rol(uint64_t x, int s) { return s ? (x << s) | (x >> (64 - s)) : x; }
static void keccakf(uint64_t* s) {
  for (int r = 0; r < 24; r++) {
    uint64_t C[5], B[25];
    for (int x = 0; x < 5; x++) C[x] = s[x] ^ s[x + 5] ^ s[x + 10] ^ s[x + 15] ^ s[x + 20];
    for (int i = 0; i < 25; i++) s[i] ^= C[(i + 4) % 5] ^ rol(C[(i + 1) % 5], 1);
    for (int x = 0; x < 5; x++)
      for (int y = 0; y < 5; y++) B[y + 5 * ((2 * x + 3 * y) % 5)] = rol(s[x + 5 * y], RO[x + 5 * y]);
    for (int x = 0; x < 5; x++)
      for (int y = 0; y < 5; y++) s[x + 5 * y] = B[x + 5 * y] ^ (~B[(x + 1) % 5 + 5 * y] & B[(x + 2) % 5 + 5 * y]);
    s[0] ^= RC[r];
  }
}
struct Shake {
  uint64_t s[25];
  unsigned pos = 0;
  Shake() { memset(s, 0, sizeof s); }
  void ab(const void* p, size_t n) {
    const uint8_t* c = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++) {
      s[pos >> 3] ^= (uint64_t)c[i] << (8 * (pos & 7));
      if (++pos == 136) { keccakf(s); pos = 0; }
    }
  }
  void fin() { s[pos >> 3] ^= 0x1FULL << (8 * (pos & 7)); s[16] ^= 0x80ULL << 56; keccakf(s); pos = 0; }
  uint8_t byte() {
    if (pos == 136) { keccakf(s); pos = 0; }
    uint8_t b = (uint8_t)(s[pos >> 3] >> (8 * (pos & 7)));
    pos++;
    return b;
  }
  uint64_t u64() { uint64_t r = 0; for (int i = 0; i < 8; i++) r |= (uint64_t)byte() << (8 * i); return r; }
};
static Shake mk(const char* d, const Bytes& sd, uint64_t idx, uint8_t tag) {
  Shake h; uint64_t L = sd.size();
  h.ab(d, strlen(d)); h.ab(&tag, 1); h.ab(&L, 8); h.ab(sd.data(), L); h.ab(&idx, 8); h.fin();
  return h;
}

// ---------------- secp256k1 ----------------
static const U P_ = {0xFFFFFFFEFFFFFC2FULL, M, M, M};
static const U N_ = {0xBFD25E8CD0364141ULL, 0xBAAEDCE6AF48A03BULL, 0xFFFFFFFFFFFFFFFEULL, M};
static const U GX = {0x59F2815B16F81798ULL, 0x029BFCDB2DCE28D9ULL, 0x55A06295CE870B07ULL, 0x79BE667EF9DCBBACULL};
static const U GY = {0x9C47D08FFB10D4B8ULL, 0xFD17B448A6855419ULL, 0x5DA4FBFC0E1108A8ULL, 0x483ADA7726A3C465ULL};
static const U PM2 = {0xFFFFFFFEFFFFFC2DULL, M, M, M};
static const U SQE = {0xFFFFFFFFBFFFFF0CULL, M, M, 0x3FFFFFFFFFFFFFFFULL};
static const U ZERO = {0, 0, 0, 0}, SEVEN = {7, 0, 0, 0};
static int cmp(const U& a, const U& b) {
  for (int i = 3; i >= 0; i--) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
  return 0;
}
static uint64_t addr(U& r, const U& a, const U& b) {
  u128 c = 0;
  for (int i = 0; i < 4; i++) { c += (u128)a[i] + b[i]; r[i] = (uint64_t)c; c >>= 64; }
  return (uint64_t)c;
}
static uint64_t subr(U& r, const U& a, const U& b) {
  uint64_t br = 0;
  for (int i = 0; i < 4; i++) { u128 d = (u128)a[i] - b[i] - br; r[i] = (uint64_t)d; br = (uint64_t)(d >> 64) & 1; }
  return br;
}
static U addm(const U& a, const U& b, const U& m) { U r; if (addr(r, a, b) || cmp(r, m) >= 0) subr(r, r, m); return r; }
static U subm(const U& a, const U& b, const U& m) { U r; if (subr(r, a, b)) addr(r, r, m); return r; }
static U mulp(const U& a, const U& b) {
  uint64_t t[8] = {0};
  for (int i = 0; i < 4; i++) {
    u128 c = 0;
    for (int j = 0; j < 4; j++) { c += (u128)a[i] * b[j] + t[i + j]; t[i + j] = (uint64_t)c; c >>= 64; }
    t[i + 4] = (uint64_t)c;
  }
  const uint64_t K = 0x1000003D1ULL;
  U r; u128 c = 0;
  for (int i = 0; i < 4; i++) { c += (u128)t[i + 4] * K + t[i]; r[i] = (uint64_t)c; c >>= 64; }
  c = (u128)(uint64_t)c * K;
  for (int i = 0; i < 4; i++) { c += r[i]; r[i] = (uint64_t)c; c >>= 64; }
  if (c) { c = K; for (int i = 0; i < 4; i++) { c += r[i]; r[i] = (uint64_t)c; c >>= 64; } }
  if (cmp(r, P_) >= 0) subr(r, r, P_);
  return r;
}
static U powp(const U& a, const U& e) {
  U r = {1, 0, 0, 0};
  for (int i = 255; i >= 0; i--) { r = mulp(r, r); if ((e[i >> 6] >> (i & 63)) & 1) r = mulp(r, a); }
  return r;
}
struct Pt { U x, y; bool inf; };
static Pt padd(const Pt& a, const Pt& b) {
  if (a.inf) return b;
  if (b.inf) return a;
  U l;
  if (a.x == b.x) {
    if (a.y != b.y || a.y == ZERO) return Pt{ZERO, ZERO, true};
    U x2 = mulp(a.x, a.x);
    l = mulp(addm(addm(x2, x2, P_), x2, P_), powp(addm(a.y, a.y, P_), PM2));
  } else {
    l = mulp(subm(b.y, a.y, P_), powp(subm(b.x, a.x, P_), PM2));
  }
  U x3 = subm(subm(mulp(l, l), a.x, P_), b.x, P_);
  return Pt{x3, subm(mulp(l, subm(a.x, x3, P_)), a.y, P_), false};
}
static Pt smul(const U& k, const Pt& p) {
  Pt r{ZERO, ZERO, true};
  for (int i = 255; i >= 0; i--) { r = padd(r, r); if ((k[i >> 6] >> (i & 63)) & 1) r = padd(r, p); }
  return r;
}
static bool onC(const Pt& a) { return !a.inf && mulp(a.y, a.y) == addm(mulp(mulp(a.x, a.x), a.x), SEVEN, P_); }
static Pt randPt(Shake& h) {
  for (;;) {
    U x; for (auto& l : x) l = h.u64();
    if (cmp(x, P_) >= 0) continue;
    U r = addm(mulp(mulp(x, x), x), SEVEN, P_), y = powp(r, SQE);
    if (mulp(y, y) != r) continue;
    if ((y[0] & 1) != (h.u64() & 1)) y = subm(ZERO, y, P_);
    return Pt{x, y, false};
  }
}
static void genEcc(const Bytes& sd, uint64_t i, U* in, U* out) {
  Shake h = mk("ecdsa_v2/input", sd, i, 0);
  Pt p = randPt(h), q;
  do q = randPt(h); while (q.x == p.x);
  Pt r = padd(p, q);
  in[0] = p.x; in[1] = p.y; in[2] = q.x; in[3] = q.y; out[0] = r.x; out[1] = r.y;
}
static void genToy(const Bytes& sd, uint64_t i, U* in, U* out) {
  Shake h = mk("ecdsa_v2/toy", sd, i, 0);
  for (int r = 0; r < 4; r++) in[r] = U{h.u64() & 0xFF, 0, 0, 0};
  out[0] = U{in[0][0] ^ in[2][0], 0, 0, 0};
  out[1] = U{in[1][0] ^ (out[0][0] & in[3][0]), 0, 0, 0};
}

// ---------------- Loader ----------------
struct Raw { uint32_t kind, pad; uint64_t f[6]; };
struct Op { uint32_t a, b, t, k; };
static const uint32_t NONE = 1u << 22;
struct Circuit {
  int W = 256; vector<Op> ops; uint64_t n = 0, Q = 0, B = 0; int64_t mq = -1, mb = -1;
  array<vector<uint32_t>, 4> reg; bool decl[4] = {false, false, false, false}; vector<uint8_t> isq; string err;
};
static bool bad(Circuit& c, const char* m) { if (c.err.empty()) c.err = m; return false; }
static const uint8_t REQ[18] = {0, 32, 32, 8, 8, 8, 4, 4, 6, 6, 6, 4, 12, 7, 7, 16, 0, 0};
static const uint8_t OPT[18] = {16, 0, 12, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 0, 0, 32};
static bool addRaw(Circuit& c, const Raw& r) {
  if (r.kind > 17) return bad(c, "kind out of range");
  const uint64_t* f = r.f; unsigned k = r.kind, pr = 0, rq = REQ[k], op = OPT[k];
  for (int i = 0; i < 6; i++) if (f[i] != M) pr |= 1u << i;
  if ((pr & rq) != rq || (pr & ~(rq | op)) || (k == 2 && (pr & 12u) != 4u && (pr & 12u) != 8u)) return bad(c, "bad operand shape");
  for (int i = 0; i < 5; i++) if (f[i] != M && f[i] >= (1ULL << 22)) return bad(c, "wire id out of range");
  if (f[5] != M && f[5] >= (1ULL << 16)) return bad(c, "register id out of range");
  if ((k == 13 || k == 14) && (f[0] == f[1] || f[0] == f[2] || f[1] == f[2])) return bad(c, "aliased operands");
  if (k >= 8 && k <= 10 && f[1] == f[2]) return bad(c, "aliased operands");
  for (int i = 0; i < 3; i++) if (f[i] != M) c.mq = max(c.mq, (int64_t)f[i]);
  for (int i = 3; i < 5; i++) if (f[i] != M) c.mb = max(c.mb, (int64_t)f[i]);
  if (k == 1) {
    if (f[5] > 3) return bad(c, "unexpected register id");
    c.decl[f[5]] = true;
  } else if (k == 2) {
    uint64_t g = f[5];
    if (g > 3) return bad(c, "append to undeclared register");
    c.decl[g] = true;
    bool wq = g < 2;
    if (wq != (f[2] != M)) return bad(c, "register wire kind mismatch");
    c.reg[g].push_back((uint32_t)(wq ? f[2] : f[3]));
    if ((int)c.reg[g].size() > c.W) return bad(c, "register too wide");
  } else if (k != 17) {
    auto o = [&](int i) { return f[i] == M ? NONE : (uint32_t)f[i]; };
    c.ops.push_back(Op{f[0] != M ? o(0) : o(3), o(1), o(2), o(4) | (k << 24)});
  }
  return true;
}
static bool finish(Circuit& c) {
  if (!c.err.empty()) return false;
  for (int g = 0; g < 4; g++) if (!c.decl[g] || (int)c.reg[g].size() != c.W) return bad(c, "registers must be 4 x W wires");
  c.Q = (uint64_t)(c.mq + 1); c.B = (uint64_t)(c.mb + 1);
  c.isq.assign(c.Q, 0); vector<uint8_t> ib(c.B, 0);
  for (int g = 0; g < 4; g++)
    for (uint32_t w : c.reg[g]) { uint8_t& x = g < 2 ? c.isq[w] : ib[w]; if (x) return bad(c, "duplicate register wire"); x = 1; }
  return true;
}
static bool loadRaws(Circuit& c, const vector<Raw>& v) {
  for (const Raw& r : v) { c.n++; if (!addRaw(c, r)) return false; }
  return finish(c);
}
static bool rdfull(int fd, uint8_t* p, size_t n) {
  while (n) { ssize_t r = read(fd, p, n); if (r < 0 && errno == EINTR) continue; if (r <= 0) return false; p += r; n -= (size_t)r; }
  return true;
}
static bool loadFile(Circuit& c, const char* path) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) return bad(c, "cannot open file");
  uint8_t h[16];
  if (!rdfull(fd, h, 16) || memcmp(h, "QECCOPSZ", 8)) { close(fd); return bad(c, "bad header"); }
  uint64_t N; memcpy(&N, h + 8, 8);
  if (N > 4000000000ULL) { close(fd); return bad(c, "N too large"); }
  int pp[2];
  if (pipe(pp)) { close(fd); return bad(c, "pipe failed"); }
  pid_t pid = fork();
  if (pid < 0) { close(fd); close(pp[0]); close(pp[1]); return bad(c, "fork failed"); }
  if (pid == 0) {
    if (dup2(fd, 0) < 0 || dup2(pp[1], 1) < 0) _exit(127);
    close(pp[0]); close(pp[1]); if (fd != 0) close(fd);
    char a0[] = "zstd", a1[] = "-dc", a2[] = "--memory=128MB"; char* av[] = {a0, a1, a2, nullptr};
    execv("/usr/bin/zstd", av); _exit(127);
  }
  close(fd); close(pp[1]);
  vector<uint8_t> buf(56 * 8192); size_t have = 0; bool ok = true;
  c.ops.reserve((size_t)min<uint64_t>(N, 1ULL << 24));
  for (;;) {
    ssize_t r = read(pp[0], buf.data() + have, buf.size() - have);
    if (r < 0) { if (errno == EINTR) continue; ok = bad(c, "read failed"); break; }
    if (r == 0) break;
    have += (size_t)r;
    size_t nr = have / 56;
    for (size_t i = 0; i < nr && ok; i++) {
      if (c.n >= N) { ok = bad(c, "trailing decompressed bytes"); break; }
      Raw w; const uint8_t* p = buf.data() + 56 * i;
      memcpy(&w.kind, p, 4); memcpy(&w.pad, p + 4, 4); memcpy(w.f, p + 8, 48);
      c.n++; ok = addRaw(c, w);
    }
    if (!ok) break;
    memmove(buf.data(), buf.data() + 56 * nr, have - 56 * nr); have -= 56 * nr;
  }
  close(pp[0]);
  int st = 0;
  while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
  if (!ok) return false;
  if (have) return bad(c, "trailing decompressed bytes");
  if (c.n != N) return bad(c, "decompressed size mismatch");
  if (!WIFEXITED(st) || WEXITSTATUS(st)) return bad(c, "zstd failed");
  return finish(c);
}

// ---------------- Simulation ----------------
struct Stats { uint64_t cm = 0, om = 0, pg = 0, ag = 0, toff = 0; };
struct Problem { int W; void (*gen)(const Bytes&, uint64_t, U*, U*); };
static inline uint64_t pc(uint64_t x) { return (uint64_t)__builtin_popcountll(x); }
static void simBatch(const Circuit& C, uint64_t act, const vector<uint64_t>& win, const vector<uint64_t>& wout, Shake rng,
                     vector<uint64_t>& q, vector<uint64_t>& bt, vector<uint64_t>& stk, Stats& s, uint64_t* ow) {
  int W = C.W;
  fill(q.begin(), q.end(), 0); fill(bt.begin(), bt.end(), 0);
  for (int j = 0; j < W; j++) {
    q[C.reg[0][j]] = win[j]; q[C.reg[1][j]] = win[W + j];
    bt[C.reg[2][j]] = win[2 * W + j]; bt[C.reg[3][j]] = win[3 * W + j];
  }
  uint64_t base = act, ph = 0, tf = 0, *Q = q.data(), *Bt = bt.data();
  stk.clear();
  for (const Op& o : C.ops) {
    unsigned k = o.k >> 24, cc = o.k & 0xFFFFFF;
    uint64_t cd = base & (cc != NONE ? Bt[cc] : M);
    switch (k) {
      case 0: ph ^= cd; break;
      case 3: Bt[o.a] ^= cd; break;
      case 4: Bt[o.a] &= ~cd; break;
      case 5: Bt[o.a] |= cd; break;
      case 6: Q[o.t] ^= cd; break;
      case 7: ph ^= Q[o.t] & cd; break;
      case 8: Q[o.t] ^= Q[o.b] & cd; break;
      case 9: ph ^= Q[o.b] & Q[o.t] & cd; break;
      case 10: { uint64_t d = (Q[o.b] ^ Q[o.t]) & cd; Q[o.b] ^= d; Q[o.t] ^= d; break; }
      case 11: { uint64_t r = rng.u64(); ph ^= Q[o.t] & r & cd; Q[o.t] &= ~cd; break; }
      case 12: { uint64_t r = rng.u64(); Bt[o.a] = (Bt[o.a] & ~cd) | (r & cd); ph ^= Q[o.t] & r & cd; Q[o.t] &= ~cd; break; }
      case 13: Q[o.t] ^= Q[o.a] & Q[o.b] & cd; tf += pc(cd); break;
      case 14: ph ^= Q[o.a] & Q[o.b] & Q[o.t] & cd; tf += pc(cd); break;
      case 15: stk.push_back(base); base &= Bt[cc]; break;
      case 16: if (!stk.empty()) { base = stk.back(); stk.pop_back(); } break;
      default: break;
    }
  }
  uint64_t cm = 0, om = 0, an = 0;
  for (int j = 0; j < W; j++) {
    ow[j] = Q[C.reg[0][j]]; ow[W + j] = Q[C.reg[1][j]];
    cm |= (ow[j] ^ wout[j]) | (ow[W + j] ^ wout[W + j]);
    om |= (Bt[C.reg[2][j]] ^ win[2 * W + j]) | (Bt[C.reg[3][j]] ^ win[3 * W + j]);
  }
  for (uint64_t i = 0; i < C.Q; i++) if (!C.isq[i]) an |= Q[i];
  s.cm += pc(cm & act); s.om += pc(om & act); s.pg += (ph & act) != 0; s.ag += (an & act) != 0; s.toff += tf;
}
static uint64_t simulate(const vector<const Circuit*>& cs, const Problem& pr, const Bytes& seed, uint64_t shots, unsigned T,
                         vector<Stats>& tot) {
  size_t nc = cs.size(); uint64_t nb = (shots + 63) / 64;
  if (T < 1) T = 1;
  if (T > nb) T = (unsigned)nb;
  atomic<uint64_t> next{0};
  vector<vector<Stats>> st(T, vector<Stats>(nc)); vector<uint64_t> dis(T, 0);
  auto work = [&](unsigned t) {
    int W = pr.W;
    vector<vector<uint64_t>> q(nc), bt(nc), ow(nc, vector<uint64_t>(2 * W));
    vector<uint64_t> stk, win(4 * W), wout(2 * W);
    for (size_t c = 0; c < nc; c++) { q[c].resize(cs[c]->Q); bt[c].resize(cs[c]->B); }
    for (uint64_t b; (b = next++) < nb;) {
      uint64_t cnt = min<uint64_t>(64, shots - 64 * b), act = cnt == 64 ? M : ((1ULL << cnt) - 1);
      fill(win.begin(), win.end(), 0); fill(wout.begin(), wout.end(), 0);
      for (uint64_t L = 0; L < cnt; L++) {
        U in[4], out[2];
        pr.gen(seed, 64 * b + L, in, out);
        for (int j = 0; j < W; j++) {
          for (int r = 0; r < 4; r++) win[r * W + j] |= ((in[r][j >> 6] >> (j & 63)) & 1) << L;
          for (int r = 0; r < 2; r++) wout[r * W + j] |= ((out[r][j >> 6] >> (j & 63)) & 1) << L;
        }
      }
      for (size_t c = 0; c < nc; c++)
        simBatch(*cs[c], act, win, wout, mk("ecdsa_v2/meas", seed, b, (uint8_t)('A' + c)), q[c], bt[c], stk, st[t][c], ow[c].data());
      if (nc == 2) { uint64_t d = 0; for (int j = 0; j < 2 * W; j++) d |= ow[0][j] ^ ow[1][j]; dis[t] += pc(d & act); }
    }
  };
  vector<thread> th;
  for (unsigned t = 0; t < T; t++) th.emplace_back(work, t);
  for (auto& x : th) x.join();
  tot.assign(nc, Stats()); uint64_t D = 0;
  for (unsigned t = 0; t < T; t++) {
    D += dis[t];
    for (size_t c = 0; c < nc; c++) {
      tot[c].cm += st[t][c].cm; tot[c].om += st[t][c].om; tot[c].pg += st[t][c].pg;
      tot[c].ag += st[t][c].ag; tot[c].toff += st[t][c].toff;
    }
  }
  return D;
}

// ---------------- Reporting ----------------
struct Sum { bool pass; double avg; long long rnd; uint64_t score; };
static Sum summ(const Circuit& c, const Stats& s, uint64_t shots) {
  Sum m;
  m.pass = c.err.empty() && !s.cm && !s.om && !s.pg && !s.ag;
  m.avg = c.err.empty() ? (double)s.toff / (double)shots : 0.0;
  m.rnd = llround(m.avg); m.score = c.Q * (uint64_t)m.rnd;
  return m;
}
typedef unsigned long long ull;
static string body(const Circuit& c, const Stats& s, uint64_t shots, const Sum& m) {
  char b[768];
  snprintf(b, sizeof b,
           "\"status\":\"%s\",\"ops\":%llu,\"qubits\":%llu,\"bits\":%llu,\"shots\":%llu,\"classical_mismatches\":%llu,"
           "\"offset_mismatches\":%llu,\"phase_garbage_batches\":%llu,\"ancilla_garbage_batches\":%llu,\"avg_toffoli\":%.6f,"
           "\"toffoli_rounded\":%lld,\"score\":%llu",
           m.pass ? "PASS" : "FAIL", (ull)c.n, (ull)c.Q, (ull)c.B, (ull)shots, (ull)s.cm, (ull)s.om, (ull)s.pg, (ull)s.ag,
           m.avg, m.rnd, (ull)m.score);
  string r = b;
  if (!c.err.empty()) r += ",\"error\":\"" + c.err + "\"";
  return r;
}

// ---------------- Self-test ----------------
static vector<Raw> toy(int v) {  // 0 valid, 1 aliased, 2 dirty, 3 phase, 4 wrong, 5 valid variant
  vector<Raw> o;
  auto op = [&](uint32_t k, uint64_t c2, uint64_t c1, uint64_t qt, uint64_t ct, uint64_t cc, uint64_t rt) {
    o.push_back(Raw{k, 0, {c2, c1, qt, ct, cc, rt}});
  };
  uint64_t A = v == 5 ? 40 : 16, A2 = v == 5 ? 48 : 24;
  for (uint64_t r = 0; r < 4; r++) {
    op(1, M, M, M, M, M, r);
    for (uint64_t i = 0; i < 8; i++) op(2, M, M, r < 2 ? 8 * r + i : M, r < 2 ? M : 8 * (r - 2) + i, M, r);
  }
  op(15, M, M, M, M, 0, M); op(0, M, M, M, M, M, M); op(0, M, M, M, M, M, M); op(16, M, M, M, M, M, M);
  for (uint64_t i = 0; i < 8; i++) { op(6, M, M, i, M, i, M); op(6, M, M, A + i, M, 8 + i, M); op(13, i, A + i, 8 + i, M, M, M); }
  if (v == 1) op(13, 0, 0, 8, M, M, M);
  for (uint64_t i = 0; i < 8; i++) {
    if (v != 2) op(6, M, M, A + i, M, 8 + i, M);
    op(13, i, 8 + i, A2 + i, M, M, M);
    op(12, M, M, A2 + i, 16 + i, M, M);
    if (v != 3) op(9, M, i, 8 + i, M, 16 + i, M);
  }
  op(10, M, A, A + 1, M, M, M); op(10, M, A, A + 1, M, M, M); op(7, M, M, A, M, M, M);
  if (v == 4) op(6, M, M, 0, M, M, M);
  return o;
}
static U randN(Shake& h) { for (;;) { U k; for (auto& l : k) l = h.u64(); if (cmp(k, N_) < 0) return k; } }
static int selfTest() {
  auto fail = [](const char* w) { printf("{\"verifier\":\"ecdsa_v2\",\"self_test\":\"FAIL\",\"failed\":\"%s\"}\n", w); return 1; };
  { Shake h; h.fin(); if (h.u64() != 0x138da80b2bddb946ULL) return fail("shake256 kat"); }
  Pt G{GX, GY, false};
  if (!onC(G)) return fail("G on curve");
  U nm1; subr(nm1, N_, U{1, 0, 0, 0});
  Pt A = smul(nm1, G);
  if (A.inf || A.x != G.x || A.y != subm(ZERO, G.y, P_)) return fail("(n-1)G == -G");
  if (!smul(N_, G).inf) return fail("nG == inf");
  Shake h = mk("ecdsa_v2/selftest", Bytes(), 0, 0);
  for (int i = 0; i < 32; i++) {
    U k1 = randN(h), k2 = randN(h);
    Pt s = padd(smul(k1, G), smul(k2, G)), t = smul(addm(k1, k2, N_), G);
    if (s.inf != t.inf || (!s.inf && (s.x != t.x || s.y != t.y || !onC(s)))) return fail("k1G+k2G");
  }
  for (uint64_t i = 0; i < 16; i++) {
    U in[4], out[2]; genEcc(Bytes{1, 2, 3}, i, in, out);
    Pt p{in[0], in[1], false}, q{in[2], in[3], false}, r{out[0], out[1], false};
    if (!onC(p) || !onC(q) || !onC(r) || p.x == q.x) return fail("input generator");
  }
  { Circuit x; if (addRaw(x, Raw{18, 0, {M, M, M, M, M, M}})) return fail("kind 18 accepted"); }
  Problem tp{8, genToy}; Bytes sd{0xC0, 0xFF, 0xEE}; const uint64_t S = 200;
  Circuit c[6];
  for (int v = 0; v < 6; v++) { c[v].W = 8; loadRaws(c[v], toy(v)); }
  if (c[1].err.empty()) return fail("aliased CCX accepted");
  for (int v : {0, 2, 3, 4, 5}) if (!c[v].err.empty()) return fail("toy circuit load");
  vector<Stats> t;
  simulate({&c[0]}, tp, sd, S, 2, t);
  Sum m = summ(c[0], t[0], S);
  if (!m.pass || m.rnd != 16 || c[0].Q != 32 || c[0].B != 24) return fail("valid circuit");
  simulate({&c[2]}, tp, sd, S, 2, t);
  if (summ(c[2], t[0], S).pass || !t[0].ag) return fail("dirty ancilla");
  simulate({&c[3]}, tp, sd, S, 2, t);
  if (summ(c[3], t[0], S).pass || !t[0].pg) return fail("uncancelled phase");
  simulate({&c[4]}, tp, sd, S, 2, t);
  if (summ(c[4], t[0], S).pass || !t[0].cm) return fail("wrong output");
  uint64_t d = simulate({&c[0], &c[5]}, tp, sd, S, 2, t);
  if (d || !summ(c[0], t[0], S).pass || !summ(c[5], t[1], S).pass || c[5].Q != 56) return fail("equiv pass");
  d = simulate({&c[0], &c[3]}, tp, sd, S, 2, t);
  if (d == 0 && summ(c[0], t[0], S).pass && summ(c[3], t[1], S).pass) return fail("equiv phase mismatch");
  printf("{\"verifier\":\"ecdsa_v2\",\"self_test\":\"PASS\"}\n");
  return 0;
}

// ---------------- CLI ----------------
static int hv(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  c = (char)(c | 32);
  return (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
}
static bool parseHex(string s, Bytes& o) {
  if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s = s.substr(2);
  if (s.empty()) return false;
  if (s.size() & 1) s = "0" + s;
  o.clear();
  for (size_t i = 0; i < s.size(); i += 2) {
    int a = hv(s[i]), b = hv(s[i + 1]);
    if (a < 0 || b < 0) return false;
    o.push_back((uint8_t)(a * 16 + b));
  }
  return true;
}
static int usage() {
  fprintf(stderr, "usage: ecdsa_v2 --self-test | --verify-ops PATH --shots N --seed HEX [--threads T] | "
                  "--equiv-ops A B --shots N --seed HEX [--threads T]\n");
  return 2;
}
int main(int argc, char** argv) {
  vector<string> a(argv + 1, argv + argc);
  if (a.size() == 1 && a[0] == "--self-test") return selfTest();
  string mode; vector<string> paths; uint64_t shots = 0; Bytes seed; bool hs = false;
  unsigned T = max(1u, thread::hardware_concurrency());
  for (size_t i = 0; i < a.size(); i++) {
    if (a[i] == "--verify-ops" && i + 1 < a.size()) { mode = "v"; paths = {a[++i]}; }
    else if (a[i] == "--equiv-ops" && i + 2 < a.size()) { mode = "e"; paths = {a[i + 1], a[i + 2]}; i += 2; }
    else if (a[i] == "--shots" && i + 1 < a.size()) shots = strtoull(a[++i].c_str(), nullptr, 10);
    else if (a[i] == "--seed" && i + 1 < a.size()) { if (!parseHex(a[++i], seed)) return usage(); hs = true; }
    else if (a[i] == "--threads" && i + 1 < a.size()) T = (unsigned)max(1ULL, strtoull(a[++i].c_str(), nullptr, 10));
    else return usage();
  }
  if (mode.empty() || !shots || !hs) return usage();
  Problem ecc{256, genEcc};
  if (mode == "v") {
    Circuit c; vector<Stats> t(1);
    if (loadFile(c, paths[0].c_str())) simulate({&c}, ecc, seed, shots, T, t);
    Sum m = summ(c, t[0], shots);
    printf("{\"verifier\":\"ecdsa_v2\",%s}\n", body(c, t[0], shots, m).c_str());
    return m.pass ? 0 : 1;
  }
  Circuit A, B; vector<Stats> t(2); uint64_t d = 0;
  bool la = loadFile(A, paths[0].c_str()), lb = loadFile(B, paths[1].c_str());
  if (la && lb) d = simulate({&A, &B}, ecc, seed, shots, T, t);
  Sum ma = summ(A, t[0], shots), mb = summ(B, t[1], shots);
  bool pass = la && lb && ma.pass && mb.pass && d == 0;
  printf("{\"verifier\":\"ecdsa_v2\",\"mode\":\"equiv\",\"status\":\"%s\",\"shots\":%llu,\"target_disagreements\":%llu,"
         "\"a\":{%s},\"b\":{%s},\"delta_b_minus_a\":{\"ops\":%lld,\"qubits\":%lld,\"bits\":%lld,\"avg_toffoli\":%.6f,"
         "\"toffoli_rounded\":%lld,\"score\":%lld}}\n",
         pass ? "PASS" : "FAIL", (ull)shots, (ull)d, body(A, t[0], shots, ma).c_str(), body(B, t[1], shots, mb).c_str(),
         (long long)B.n - (long long)A.n, (long long)B.Q - (long long)A.Q, (long long)B.B - (long long)A.B, mb.avg - ma.avg,
         mb.rnd - ma.rnd, (long long)mb.score - (long long)ma.score);
  return pass ? 0 : 1;
}
