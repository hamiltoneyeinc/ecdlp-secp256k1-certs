// Independent C++17 verifier for the QECCOPSZ secp256k1 point-addition ABI.
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <exception>
#include <fcntl.h>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <vector>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using U = uint64_t;
using Wide = __uint128_t;
using Byte = uint8_t;
constexpr U none = UINT64_MAX;

void check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
[[noreturn]] void sysfail(const char *operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}
U little(const Byte *p, unsigned bytes) {
    U result = 0;
    for (unsigned i = 0; i < bytes; ++i) result |= U(p[i]) << (8*i);
    return result;
}
unsigned nibble(char c) {
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    throw std::runtime_error("invalid hexadecimal digit");
}
std::vector<Byte> hexbytes(std::string_view s) {
    if (s.substr(0,2) == "0x" || s.substr(0,2) == "0X") s.remove_prefix(2);
    check(!s.empty(), "empty hex string");
    std::vector<Byte> bytes;
    size_t i = s.size()%2;
    if (i) bytes.push_back(nibble(s[0]));
    for (; i < s.size(); i+=2) bytes.push_back(16*nibble(s[i])+nibble(s[i+1]));
    return bytes;
}

// FIPS 202. The byte/word conversions are explicitly little endian.
class Shake {
    std::array<U,25> a{};
    unsigned pos = 0;
    static U rot(U x, unsigned n) { return n ? (x<<n | x>>(64-n)) : x; }
    void permute() {
        static constexpr U rc[] = {
            0x1,0x8082,0x800000000000808a,0x8000000080008000,
            0x808b,0x80000001,0x8000000080008081,0x8000000000008009,
            0x8a,0x88,0x80008009,0x8000000a,0x8000808b,0x800000000000008b,
            0x8000000000008089,0x8000000000008003,0x8000000000008002,
            0x8000000000000080,0x800a,0x800000008000000a,0x8000000080008081,
            0x8000000000008080,0x80000001,0x8000000080008008};
        static constexpr unsigned rho[] = {0,1,62,28,27,36,44,6,55,20,3,10,43,
                                           25,39,41,45,15,21,8,18,2,61,56,14};
        for (U r : rc) {
            U c[5], b[25];
            for (int x=0; x<5; ++x) c[x]=a[x]^a[x+5]^a[x+10]^a[x+15]^a[x+20];
            for (int y=0; y<5; ++y) for (int x=0; x<5; ++x) {
                U t = a[x+5*y] ^ c[(x+4)%5] ^ rot(c[(x+1)%5],1);
                b[y+5*((2*x+3*y)%5)] = rot(t,rho[x+5*y]);
            }
            for (int y=0; y<5; ++y) for (int x=0; x<5; ++x)
                a[5*y+x] = b[5*y+x] ^ (~b[5*y+(x+1)%5] & b[5*y+(x+2)%5]);
            a[0] ^= r;
        }
    }
    void xorbyte(unsigned i, Byte v) { a[i/8] ^= U(v) << (8*(i%8)); }
public:
    void absorb(Byte v) {
        xorbyte(pos++,v);
        if (pos == 136) { permute(); pos=0; }
    }
    void finish() { xorbyte(pos,0x1f); xorbyte(135,0x80); pos=136; }
    Byte byte() {
        if (pos == 136) { permute(); pos=0; }
        unsigned i=pos++;
        return Byte(a[i/8] >> (8*(i%8)));
    }
    U word() {
        U result=0;
        for (unsigned i=0; i<8; ++i) result |= U(byte()) << (8*i);
        return result;
    }
};
Shake stream(const std::vector<Byte>& seed, Byte role, U batch) {
    Shake s;
    for (char c : std::string_view("ecdsa_v1")) s.absorb(c);
    s.absorb(role); // 0: common inputs, 1/2: independent circuit measurements.
    for (unsigned i=0; i<8; ++i) s.absorb(Byte(batch >> (i*8)));
    for (Byte v : seed) s.absorb(v);
    s.finish();
    return s;
}

using F = std::array<U,4>; // Least significant limb first, canonical field elements.
constexpr U fold = 0x1000003d1ULL; // 2^256 == fold (mod p)
constexpr F prime{0xfffffffefffffc2f,none,none,none};
constexpr F order{0xbfd25e8cd0364141,0xbaaedce6af48a03b,0xfffffffffffffffe,none};
F number(std::string_view hex) {
    auto bytes=hexbytes(hex);
    check(bytes.size()<=32,"oversize uint256");
    F out{};
    for (size_t i=0; i<bytes.size(); ++i)
        out[i/8] |= U(bytes[bytes.size()-1-i]) << (8*(i%8));
    return out;
}
bool less(const F& a, const F& b) {
    return std::lexicographical_compare(a.rbegin(),a.rend(),b.rbegin(),b.rend());
}
F raw_sub(const F& a, const F& b) {
    F r;
    U borrow=0;
    for (unsigned i=0; i<4; ++i) {
        Wide t=Wide(b[i])+borrow;
        r[i]=a[i]-U(t);
        borrow=Wide(a[i])<t;
    }
    return r;
}
F add_mod(const F& a, const F& b, const F& m=prime) {
    F r;
    U carry=0;
    for (unsigned i=0; i<4; ++i) {
        Wide t=Wide(a[i])+b[i]+carry;
        r[i]=U(t); carry=U(t>>64);
    }
    // a+b < 2m. Wrapped subtraction also handles the 257th bit.
    return carry || !less(r,m) ? raw_sub(r,m) : r;
}
F sub(const F& a, const F& b) {
    return less(a,b) ? raw_sub(prime,raw_sub(b,a)) : raw_sub(a,b);
}
F mul(const F& a, const F& b) {
    std::array<U,8> product{};
    for (unsigned i=0; i<4; ++i) {
        U carry=0;
        for (unsigned j=0; j<4; ++j) {
            Wide t=Wide(a[i])*b[j]+product[i+j]+carry;
            product[i+j]=U(t); carry=U(t>>64);
        }
        product[i+4]=carry;
    }
    F r;
    U carry=0;
    for (unsigned i=0; i<4; ++i) {
        Wide t=Wide(product[i+4])*fold+product[i]+carry;
        r[i]=U(t); carry=U(t>>64);
    }
    while (carry) {
        Wide t=Wide(carry)*fold;
        for (U& limb : r) { t+=limb; limb=U(t); t>>=64; }
        carry=U(t);
    }
    return less(r,prime) ? r : raw_sub(r,prime);
}
bool bit(const F& a, unsigned i) { return (a[i/64] >> (i%64)) & 1; }
F inverse(const F& a) {
    check(a!=F{}, "inverse of zero");
    const F e=raw_sub(prime,F{2});
    F r{1};
    for (int i=255; i>=0; --i) {
        r=mul(r,r);
        if (bit(e,i)) r=mul(r,a);
    }
    return r;
}
struct Point { F x{}, y{}; bool infinity=true; };
const Point generator{
    number("79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798"),
    number("483ada7726a3c4655da4fbfc0e1108a8fd17b448a68554199c47d08ffb10d4b8"),false};
bool operator==(const Point& a, const Point& b) {
    return a.infinity==b.infinity && (a.infinity || (a.x==b.x && a.y==b.y));
}
Point add(const Point& a, const Point& b) {
    if (a.infinity) return b;
    if (b.infinity) return a;
    F slope;
    if (a.x==b.x) {
        if (a.y!=b.y || a.y==F{}) return {};
        F xx=mul(a.x,a.x);
        slope=mul(add_mod(add_mod(xx,xx),xx),inverse(add_mod(a.y,a.y)));
    } else slope=mul(sub(b.y,a.y),inverse(sub(b.x,a.x)));
    F x=sub(sub(mul(slope,slope),a.x),b.x);
    return {x,sub(mul(slope,sub(a.x,x)),a.y),false};
}
Point times_g(const F& k) {
    // Row i stores the affine points d * 16^i G. Shared immutable after initialization.
    static const auto table=[] {
        std::array<std::array<Point,16>,64> t{};
        Point base=generator;
        for (auto& row : t) {
            row[1]=base;
            for (int d=2; d<16; ++d) row[d]=add(row[d-1],base);
            base=add(row[8],row[8]);
        }
        return t;
    }();
    Point r;
    for (unsigned i=0; i<64; ++i) {
        unsigned digit=(k[i/16]>>(4*(i%16)))&15;
        if (digit) r=add(r,table[i][digit]);
    }
    return r;
}
F scalar(Shake& s) {
    F k;
    do { for (U& limb : k) limb=s.word(); } while (k==F{} || !less(k,order));
    return k;
}

struct Fd {
    int n;
    explicit Fd(int fd): n(fd) { if (n<0) sysfail("open"); }
    Fd(const Fd&)=delete;
    ~Fd() { close_fd(); }
    void close_fd() { if (n>=0) { close(n); n=-1; } }
};
ssize_t read_some(int fd, Byte *p, size_t n) {
    ssize_t got;
    do { got=read(fd,p,n); } while (got<0 && errno==EINTR);
    if (got<0) sysfail("read");
    return got;
}
void read_exact(int fd, Byte *p, size_t n) {
    while (n) {
        auto got=read_some(fd,p,n);
        check(got!=0,"truncated QECCOPSZ stream");
        p+=got; n-=size_t(got);
    }
}
// zstd -dc accepts concatenated and skippable frames. Walk only the frame
// headers using pread, leaving the open file description positioned at byte 16.
void single_frame(int fd) {
    struct stat st{};
    if (fstat(fd,&st)<0) sysfail("fstat");
    check(S_ISREG(st.st_mode),"ops path must be a regular file");
    U size=U(st.st_size), pos=16;
    auto take=[&](unsigned n) {
        check(pos<=size && n<=size-pos,"truncated zstd frame");
        Byte buf[4];
        ssize_t got;
        do { got=pread(fd,buf,n,off_t(pos)); } while (got<0 && errno==EINTR);
        if (got<0) sysfail("pread");
        check(got==n,"short zstd frame header");
        pos+=n;
        return little(buf,n);
    };
    check(take(4)==0xfd2fb528,"expected one standard zstd frame");
    unsigned desc=take(1), single=(desc>>5)&1;
    const unsigned dict_bytes[]={0,1,2,4}, size_bytes[]={single,2,4,8};
    pos+=1-single+dict_bytes[desc&3]+size_bytes[desc>>6];
    U header;
    do {
        header=take(3);
        unsigned type=(header>>1)&3;
        check(type!=3,"reserved zstd block type");
        pos+=type==1 ? 1 : header>>3;
    } while (!(header&1));
    if (desc&4) pos+=4;
    check(pos==size,"trailing or truncated zstd frame");
}
class Decoder {
    pid_t pid=-1;
    int out=-1;
    int reap() noexcept {
        if (out>=0) { close(out); out=-1; }
        int status=0;
        pid_t r;
        do { r=waitpid(pid,&status,0); } while (r<0 && errno==EINTR);
        pid=-1;
        return r>=0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
public:
    explicit Decoder(int input) {
        int p[2];
        if (pipe(p)<0) sysfail("pipe");
        Fd writer(p[1]);
        pid=fork();
        if (pid<0) { int e=errno; close(p[0]); errno=e; sysfail("fork"); }
        if (pid==0) {
            close(p[0]);
            if (dup2(input,0)<0 || dup2(p[1],1)<0) _exit(126);
            if (input>2) close(input);
            if (p[1]>2) close(p[1]);
            char path[]="/usr/bin/zstd", dc[]="-dc", mem[]="--memory=128MB";
            char *args[]={path,dc,mem,nullptr};
            execv(path,args);
            _exit(127);
        }
        out=p[0];
    }
    Decoder(const Decoder&)=delete;
    ~Decoder() { if (pid>0) reap(); }
    int fd() const { return out; }
    void finish() {
        Byte extra;
        check(!read_some(out,&extra,1),"trailing decompressed bytes");
        check(reap()==0,"zstd failed to decode frame");
    }
};

enum Kind : U { Neg, Register, Append, BitInvert, BitStore0, BitStore1, X, Z, CX,
                CZ, Swap, R, Hmr, CCX, CCZ, Push, Pop, Debug };
struct Record {
    Kind k;
    U q2=none,q1=none,q=none,c=none,cond=none,r=none;
    void validate() const {
        constexpr unsigned Q2=1,Q1=2,Q=4,C=8,REG=16;
        unsigned fields=(q2!=none)*Q2+(q1!=none)*Q1+(q!=none)*Q+(c!=none)*C+(r!=none)*REG;
        bool ok=false;
        switch (k) {
        case CCX: case CCZ: ok=fields==(Q2|Q1|Q) && q2!=q1 && q1!=q && q!=q2; break;
        case CX: case CZ: case Swap: ok=fields==(Q1|Q) && q1!=q; break;
        case X: case Z: case R: ok=fields==Q; break;
        case Hmr: ok=fields==(Q|C); break;
        case BitInvert: case BitStore0: case BitStore1: ok=fields==C; break;
        case Neg: ok=fields==0; break;
        case Push: ok=fields==0 && cond!=none; break;
        case Pop: case Debug: ok=fields==0 && cond==none; break;
        case Register: ok=r!=none; break;
        case Append: ok=r!=none && ((q!=none)!=(c!=none)); break;
        }
        check(ok,"invalid operands or aliased gate");
    }
};
struct Wires {
    std::unordered_map<U,size_t> slots;
    U extent=0;
    U intern(U id) {
        if (id==none) return none;
        extent=std::max(extent,id+1);
        return slots.try_emplace(id,slots.size()).first->second;
    }
};
// Replay from an unlinked, read-only mapped instruction file. Large circuits
// need bounded ingestion memory and share the same pages across all workers.
struct Gate { Kind k; U q2,q1,target,condition; }; // q1 holds Hmr's bit destination.
class Program {
    struct Close { void operator()(FILE *f) const { fclose(f); } };
    std::unique_ptr<FILE,Close> file;
    const Gate *data=nullptr;
    size_t count=0;
public:
    Program() {
        file.reset(std::tmpfile());
        if (!file) sysfail("temporary instruction file");
    }
    Program(const Program&)=delete;
    ~Program() { if (data) munmap(const_cast<Gate*>(data),count*sizeof(Gate)); }
    void put(const Gate& g) {
        if (fwrite(&g,sizeof g,1,file.get())!=1) sysfail("write instructions");
        ++count;
    }
    void finish() {
        if (fflush(file.get())!=0) sysfail("flush instructions");
        if (count) {
            void *p=mmap(nullptr,count*sizeof(Gate),PROT_READ,MAP_PRIVATE,fileno(file.get()),0);
            if (p==MAP_FAILED) sysfail("map instructions");
            data=static_cast<const Gate*>(p);
        }
        file.reset();
    }
    const Gate *begin() const { return data; }
    const Gate *end() const { return count ? data+count : data; }
};
struct Circuit {
    Program gates;
    Wires qubits,bits;
    U ops=0;
    std::array<std::vector<U>,4> reg;
    std::array<bool,4> declared{};
    std::vector<bool> target_wire;
    size_t depth=0;

    void consume(const Record& op) {
        op.validate();
        U q2=qubits.intern(op.q2),q1=qubits.intern(op.q1),q=qubits.intern(op.q);
        U c=bits.intern(op.c),cond=bits.intern(op.cond);
        if (op.k==Register || op.k==Append) {
            check(op.r<4,"register id outside ABI");
            if (op.k==Register) {
                check(!declared[op.r],"duplicate register declaration");
                declared[op.r]=true;
            } else {
                auto& wires=reg[op.r];
                check(wires.size()<256 && ((op.r<2)==(q!=none)),"register width or wire type");
                wires.push_back(q!=none ? q : c);
            }
        } else if (op.k!=Debug) {
            if (op.k==Push) ++depth;
            if (op.k==Pop) { check(depth>0,"condition stack underflow"); --depth; }
            gates.put({op.k,q2,op.k==Hmr ? c : q1,q==none ? c : q,cond});
        }
    }
    explicit Circuit(const std::string& path, bool require_abi=true) {
        Fd input(open(path.c_str(),O_RDONLY));
        Byte h[16];
        read_exact(input.n,h,sizeof h);
        check(!memcmp(h,"QECCOPSZ",8),"bad QECCOPSZ magic");
        ops=little(h+8,8);
        check(ops<=4000000000ULL,"operation count exceeds format limit");
        single_frame(input.n);
        Decoder decoder(input.n);
        std::array<Byte,56*1024> buf;
        for (U i=0; i<ops;) {
            size_t n=std::min<U>(1024,ops-i);
            read_exact(decoder.fd(),buf.data(),n*56);
            for (size_t j=0; j<n; ++j,++i) {
                const Byte *p=buf.data()+56*j;
                try {
                    U k=little(p,4);
                    check(k<=Debug,"unknown operation kind");
                    consume({Kind(k),little(p+8,8),little(p+16,8),little(p+24,8),
                             little(p+32,8),little(p+40,8),little(p+48,8)});
                } catch (const std::runtime_error& e) {
                    throw std::runtime_error("record "+std::to_string(i)+": "+e.what());
                }
            }
        }
        decoder.finish();
        check(depth==0,"unclosed condition stack");
        target_wire.resize(qubits.slots.size());
        std::vector<bool> offset_wire(bits.slots.size());
        for (unsigned r=0; r<4; ++r) {
            if (require_abi) check(declared[r] && reg[r].size()==256,"incomplete register ABI");
            auto& used=r<2 ? target_wire : offset_wire;
            for (U w : reg[r]) { check(!used[w],"aliased register wire"); used[w]=true; }
        }
        gates.finish();
    }
};

struct State {
    std::vector<U> q,b;
    U phase=0,toffoli=0; // A single batch executes at most 64 * 4e9 Toffolis.
    explicit State(const Circuit& c): q(c.qubits.slots.size()), b(c.bits.slots.size()) {}
    void execute(const Program& gates, U active, Shake rng) {
        std::vector<U> stack;
        U enabled=active;
        for (const Gate& g : gates) {
            const U cond=g.condition==none ? enabled : enabled & b[g.condition];
            const U t=g.target, a=g.q1;
            switch (g.k) {
            case Neg: phase^=cond; break;
            case BitInvert: b[t]^=cond; break;
            case BitStore0: b[t]&=~cond; break;
            case BitStore1: b[t]|=cond; break;
            case X: q[t]^=cond; break;
            case Z: phase^=q[t]&cond; break;
            case CX: q[t]^=q[a]&cond; break;
            case CZ: phase^=q[a]&q[t]&cond; break;
            case Swap: {
                U diff=(q[a]^q[t])&cond;
                q[a]^=diff; q[t]^=diff;
                break;
            }
            case R: phase^=q[t]&rng.word()&cond; q[t]&=~cond; break;
            case Hmr: {
                U m=rng.word()&cond;
                phase^=q[t]&m; b[a]=(b[a]&~cond)|m; q[t]&=~cond;
                break;
            }
            case CCX: q[t]^=q[g.q2]&q[a]&cond; toffoli+=__builtin_popcountll(cond); break;
            case CCZ: phase^=q[g.q2]&q[a]&q[t]&cond; toffoli+=__builtin_popcountll(cond); break;
            case Push: stack.push_back(enabled); enabled=cond; break;
            case Pop: enabled=stack.back(); stack.pop_back(); break;
            case Register: case Append: case Debug: break;
            }
        }
    }
};

using Planes=std::array<U,256>;
using Coordinates=std::array<Planes,2>;
U mask(unsigned lanes) { return lanes==64 ? none : (U(1)<<lanes)-1; }
struct Batch {
    Coordinates target{},offset{},sum{};
    U active;
    explicit Batch(unsigned lanes): active(mask(lanes)) {}
    void put(unsigned lane, const Point& p, const Point& q, const Point& expected) {
        auto pack=[lane](Coordinates& dst,const Point& point) {
            for (unsigned i=0; i<256; ++i) {
                dst[0][i]|=U(bit(point.x,i))<<lane;
                dst[1][i]|=U(bit(point.y,i))<<lane;
            }
        };
        pack(target,p); pack(offset,q); pack(sum,expected);
    }
};
Batch inputs(unsigned lanes, Shake rng) {
    Batch batch(lanes);
    for (unsigned lane=0; lane<lanes; ++lane) {
        Point p=times_g(scalar(rng)), q;
        do { q=times_g(scalar(rng)); } while (p.x==q.x);
        batch.put(lane,p,q,add(p,q));
    }
    return batch;
}
struct Stats {
    U classical=0,offset=0,phase=0,ancilla=0;
    Wide toffoli=0;
    bool pass() const { return !(classical || offset || phase || ancilla); }
    void merge(const Stats& s) {
        classical+=s.classical; offset+=s.offset; phase+=s.phase;
        ancilla+=s.ancilla; toffoli+=s.toffoli;
    }
};
Coordinates verify_batch(const Circuit& c, const Batch& input, Shake rng, Stats& total) {
    State s(c);
    for (unsigned d=0; d<2; ++d) for (unsigned i=0; i<256; ++i) {
        s.q[c.reg[d][i]]=input.target[d][i];
        s.b[c.reg[d+2][i]]=input.offset[d][i];
    }
    s.execute(c.gates,input.active,rng);
    Coordinates output;
    U wrong=0,changed=0,garbage=0;
    for (unsigned d=0; d<2; ++d) for (unsigned i=0; i<256; ++i) {
        output[d][i]=s.q[c.reg[d][i]];
        wrong|=output[d][i]^input.sum[d][i];
        changed|=s.b[c.reg[d+2][i]]^input.offset[d][i];
    }
    for (size_t i=0; i<s.q.size(); ++i) if (!c.target_wire[i]) garbage|=s.q[i];
    total.classical+=__builtin_popcountll(wrong&input.active);
    total.offset+=__builtin_popcountll(changed&input.active);
    total.phase+=(s.phase&input.active)!=0;
    total.ancilla+=(garbage&input.active)!=0;
    total.toffoli+=s.toffoli;
    return output;
}
struct Result {
    Stats a,b;
    U unequal=0;
};
Result simulate(const Circuit& a, const Circuit *b, U shots,
                const std::vector<Byte>& seed, U threads) {
    const U batches=1+(shots-1)/64;
    std::atomic<U> next{0};
    std::atomic<bool> stop{false};
    std::exception_ptr error;
    std::mutex lock;
    Result result;
    auto worker=[&] {
        try {
            Result local;
            while (!stop.load(std::memory_order_relaxed)) {
                U i=next.fetch_add(1,std::memory_order_relaxed);
                if (i>=batches) break;
                Batch input=inputs(std::min<U>(64,shots-i*64),stream(seed,0,i));
                auto left=verify_batch(a,input,stream(seed,1,i),local.a);
                if (b) {
                    auto right=verify_batch(*b,input,stream(seed,2,i),local.b);
                    U diff=0;
                    for (unsigned d=0; d<2; ++d) for (unsigned j=0; j<256; ++j)
                        diff|=left[d][j]^right[d][j];
                    local.unequal+=__builtin_popcountll(diff&input.active);
                }
            }
            std::lock_guard<std::mutex> guard(lock);
            result.a.merge(local.a); result.b.merge(local.b); result.unequal+=local.unequal;
        } catch (...) {
            stop=true;
            std::lock_guard<std::mutex> guard(lock);
            if (!error) error=std::current_exception();
        }
    };
    std::vector<std::thread> pool;
    try {
        for (U i=1; i<std::min(threads,batches); ++i) pool.emplace_back(worker);
        worker();
    } catch (...) {
        stop=true;
        for (auto& t : pool) t.join();
        throw;
    }
    for (auto& t : pool) t.join();
    if (error) std::rethrow_exception(error);
    return result;
}

// Sub-block contracts use original wire IDs so different internal layouts
// can be compared. Every unlisted qubit starts clean and must be restored.
struct Port { U id, initial; bool classical=false, borrowed=false; };
struct BlockResult {
    std::vector<U> output;
    U phase,toffoli,garbage=0;
};
BlockResult run_block(const Circuit& c, const std::vector<Port>& ports,U active,Shake rng) {
    State s(c);
    std::vector<bool> exposed(s.q.size());
    for (const auto& p : ports) {
        const auto& slots=p.classical ? c.bits.slots : c.qubits.slots;
        auto it=slots.find(p.id);
        if (it==slots.end()) continue; // An untouched port is the identity.
        (p.classical ? s.b : s.q)[it->second]=p.initial&active;
        if (!p.classical) exposed[it->second]=true;
    }
    s.execute(c.gates,active,rng);
    BlockResult out{{},s.phase,s.toffoli};
    for (const auto& p : ports) {
        const auto& slots=p.classical ? c.bits.slots : c.qubits.slots;
        auto it=slots.find(p.id);
        U value=it==slots.end() ? p.initial : (p.classical ? s.b : s.q)[it->second];
        out.output.push_back(value&active);
        if (p.borrowed) out.garbage|=(value^p.initial)&active;
    }
    for (size_t i=0; i<s.q.size(); ++i) if (!exposed[i]) out.garbage|=s.q[i]&active;
    return out;
}
bool equivalent(const BlockResult& a,const BlockResult& b) {
    return a.output==b.output && a.phase==b.phase && !a.garbage && !b.garbage;
}

std::string decimal(__int128 v) {
    if (v<0) return "-"+decimal(-v);
    std::string s;
    do { s.push_back(char('0'+v%10)); v/=10; } while (v);
    return {s.rbegin(),s.rend()};
}
Wide rounded(const Stats& s,U shots) { return (s.toffoli+shots/2)/shots; }
Wide score(const Circuit& c,const Stats& s,U shots) {
    return c.qubits.extent*rounded(s,shots);
}
const char *status(bool pass) { return pass ? "PASS" : "FAIL"; }
void metrics(const Circuit& c,const Stats& s,U shots) {
    std::cout << "\"status\":\"" << status(s.pass()) << "\",\"ops\":" << c.ops
              << ",\"qubits\":" << c.qubits.extent << ",\"bits\":" << c.bits.extent
              << ",\"shots\":" << shots << ",\"classical_mismatches\":" << s.classical
              << ",\"offset_mismatches\":" << s.offset << ",\"phase_garbage_batches\":" << s.phase
              << ",\"ancilla_garbage_batches\":" << s.ancilla
              << ",\"avg_toffoli\":" << std::setprecision(std::numeric_limits<long double>::max_digits10)
              << static_cast<long double>(s.toffoli)/shots
              << ",\"toffoli_rounded\":" << decimal(rounded(s,shots))
              << ",\"score\":" << decimal(score(c,s,shots));
}
bool report(const Circuit& a,const Circuit *b,const Result& r,U shots) {
    bool pass=r.a.pass() && r.b.pass() && r.unequal==0;
    std::cout << "{\"verifier\":\"ecdsa_v1\",";
    if (!b) metrics(a,r.a,shots);
    else {
        std::cout << "\"mode\":\"equiv-ops\",\"status\":\"" << status(pass)
                  << "\",\"shots\":" << shots << ",\"target_disagreements\":" << r.unequal
                  << ",\"a\":{";
        metrics(a,r.a,shots);
        std::cout << ",\"toffoli_gates\":" << decimal(r.a.toffoli) << "},\"b\":{";
        metrics(*b,r.b,shots);
        auto delta=[](Wide left,Wide right) { return decimal(__int128(right)-__int128(left)); };
        std::cout << ",\"toffoli_gates\":" << decimal(r.b.toffoli)
                  << "},\"delta_b_minus_a\":{\"qubits\":" << delta(a.qubits.extent,b->qubits.extent)
                  << ",\"toffoli_gates\":" << delta(r.a.toffoli,r.b.toffoli)
                  << ",\"avg_toffoli_numerator\":" << delta(r.a.toffoli,r.b.toffoli)
                  << ",\"avg_toffoli_denominator\":" << shots
                  << ",\"toffoli_rounded\":" << delta(rounded(r.a,shots),rounded(r.b,shots))
                  << ",\"score\":" << delta(score(a,r.a,shots),score(*b,r.b,shots)) << '}';
    }
    std::cout << "}\n";
    return pass;
}

// Test fixtures use a standard Zstandard frame with one uncompressed block.
// Reading them goes through the same validator and zstd subprocess as the CLI.
struct FixtureFile {
    char path[40]="/tmp/ecdsa_v1.XXXXXX";
    Fd fd{mkstemp(path)};
    ~FixtureFile() { unlink(path); }
};
std::unique_ptr<Circuit> fixture(const std::vector<Record>& records,bool abi=false) {
    FixtureFile f;
    std::vector<Byte> data;
    auto le=[&](U x,unsigned n) {
        for (unsigned i=0; i<n; ++i) data.push_back(Byte(x>>(8*i)));
    };
    for (char c : std::string_view("QECCOPSZ")) data.push_back(c);
    le(records.size(),8);
    size_t bytes=56*records.size();
    check(bytes<=131072,"test fixture exceeds raw block size");
    le(0xfd2fb528,4); le(0xa0,1); le(bytes,4); le(bytes*8+1,3);
    for (auto& g : records) {
        le(g.k,4); le(0,4);
        for (U field : {g.q2,g.q1,g.q,g.c,g.cond,g.r}) le(field,8);
    }
    for (size_t pos=0; pos<data.size();) {
        auto n=write(f.fd.n,data.data()+pos,data.size()-pos);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) sysfail("write fixture");
        pos+=size_t(n);
    }
    f.fd.close_fd();
    return std::make_unique<Circuit>(f.path,abi);
}
void shake_test() {
    Shake s;
    for (int i=0; i<200; ++i) s.absorb(Byte(i));
    s.finish();
    auto head=hexbytes("4ee1ca03272b05d3bfb1e1c79a967f82");
    for (Byte b : head) check(s.byte()==b,"SHAKE256 absorption");
    for (int i=16; i<128; ++i) s.byte();
    auto tail=hexbytes("b8012cc52b76e6d24a80fa3692d02a03634b34b2fb336232e4c027dca0cc4bd0");
    for (Byte b : tail) check(s.byte()==b,"SHAKE256 squeezing");
}
const Point twice{
    number("c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5"),
    number("1ae168fea63dc339a3c58419466ceaeef7f632653266d0e1236431a950cfe52a"),false};
const Point thrice{
    number("f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9"),
    number("388f7b0f632de8140fe337e62a37f3566500a99934c2231b6cb9fd7584b8e672"),false};
void curve_test() {
    const Point& g=generator;
    check(mul(g.y,g.y)==add_mod(mul(mul(g.x,g.x),g.x),F{7}),"G off curve");
    check(add(g,g)==twice && times_g(F{2})==twice,"2G");
    check(add(twice,g)==thrice && times_g(F{3})==thrice,"3G");
    Point negative{g.x,sub(F{},g.y),false};
    check(times_g(raw_sub(order,F{1}))==negative && add(g,negative).infinity,"(n-1)G");
    check(times_g(order).infinity && times_g(F{}).infinity,"identity point");
    F minus1=raw_sub(prime,F{1});
    check(mul(minus1,minus1)==F{1} && add_mod(minus1,F{1})==F{} &&
          add_mod(minus1,minus1)==raw_sub(prime,F{2}),"field reduction boundary");
    Shake rng=stream({0x51},0,0);
    for (unsigned i=0; i<32; ++i) {
        F a=scalar(rng),b=scalar(rng);
        check(add(times_g(a),times_g(b))==times_g(add_mod(a,b,order)),"scalar sum");
    }
}
void block_test() {
    const Record ccx{CCX,0,1,2}, cx{CX,none,0,1};
    auto adder=fixture({ccx,cx});
    // All 16 assignments of three data wires and a dirty borrowed wire.
    std::vector<Port> ports={{0,0xaaaa},{1,0xcccc},{2,0xf0f0},{3,0xff00,false,true}};
    auto run=[&](const Circuit& c,Byte role) {
        return run_block(c,ports,0xffff,stream({0x42},role,0));
    };
    auto sum=run(*adder,1);
    check(sum.output[0]==0xaaaa && sum.output[1]==(0xaaaa^0xcccc) &&
          sum.output[2]==(0xf0f0^(0xaaaa&0xcccc)) && !sum.garbage && !sum.phase &&
          sum.toffoli==16,"reversible half adder");

    // Two implementations of a controlled swap. The second computes a
    // redundant Toffoli pair into a dirty borrowed bit and restores it.
    Record first{CX,none,2,1}, middle{CCX,0,1,2}, reverse{CCX,0,2,1}, last{CX,none,1,2};
    auto a=fixture({first,middle,first});
    std::vector<Record> gates={last,reverse,last,{CCX,0,2,3},{CCX,0,2,3}};
    auto b=fixture(gates);
    auto left=run(*a,1), right=run(*b,2);
    U exchanged=(ports[1].initial^ports[2].initial)&ports[0].initial;
    check(left.output[1]==(ports[1].initial^exchanged) &&
          left.output[2]==(ports[2].initial^exchanged) && equivalent(left,right) &&
          right.toffoli-left.toffoli==32,"controlled swap equivalence or cost delta");
    gates.push_back({Z,none,none,0});
    auto with_phase=run(*fixture(gates),2);
    check(!equivalent(left,with_phase) && left.output==with_phase.output &&
          left.phase!=with_phase.phase,"sub-block phase difference escaped");
    // Clearing the borrowed wire would pass if every test initialized it to zero.
    gates.back()={Swap,none,3,4};
    auto dirty=run(*fixture(gates),2);
    check(!equivalent(left,dirty) && dirty.output[3]==0 && dirty.garbage==ports[3].initial &&
          !equivalent(dirty,dirty),"borrowed wire restoration escaped");
}
void condition_test() {
    // Mask the nested stack, mutate its source, then change it again after pop.
    const U active=mask(33), a=0x1a55af00f, b=0x16789cdef;
    const std::vector<Record> gates={
        {Push,none,none,none,none,10},{Push,none,none,none,none,11},
        {BitStore0,none,none,none,10},{CCX,1,2,3},{CCZ,1,2,3},{Pop},
        {Hmr,none,none,4,12},{Pop},{R,none,none,5,none,11},
        {Neg,none,none,none,none,10},{BitInvert,none,none,none,10},
        {BitStore1,none,none,none,11,10},{Debug}};
    auto c=fixture(gates);
    const std::vector<Port> ports={{1,active},{2,active},{3,0},{4,active},{5,active},
                                   {10,a,true},{11,b,true},{12,active,true}};
    Shake rng=stream({0x33},1,0);
    auto result=run_block(*c,ports,active,rng);
    U measured=rng.word()&a,reset=rng.word()&b,remaining=a&~b;
    check(result.toffoli==2*U(__builtin_popcountll(a&b)) &&
          result.phase==((a&b)^measured^reset^remaining) &&
          result.output==std::vector<U>({active,active,a&b,active&~a,active&~b,
                                        active^remaining,b|(active^remaining),measured|(active&~a)}),
          "nested/direct conditions, measurement, reset, or partial batch");
}
void abi_test() {
    std::vector<Record> records;
    for (U r=0; r<4; ++r) {
        for (U i=0; i<256; ++i) {
            U wire=256*(r%2)+i;
            records.push_back({Append,none,none,r<2 ? wire : none,r>=2 ? wire : none,none,r});
        }
        records.push_back({Register,none,none,none,none,none,r});
    }
    // Fixed known-answer vector G + 2G = 3G. The fixture implements the
    // reversible XOR translation for this vector only.
    for (unsigned i=0; i<256; ++i) {
        if (bit(generator.x,i)!=bit(thrice.x,i)) records.push_back({X,none,none,i});
        if (bit(generator.y,i)!=bit(thrice.y,i)) records.push_back({X,none,none,256+i});
    }
    Batch batch(3);
    for (unsigned i=0; i<3; ++i) batch.put(i,generator,twice,thrice);
    auto verify=[&] {
        auto c=fixture(records,true);
        Stats s;
        verify_batch(*c,batch,stream({0x37},1,0),s);
        return s;
    };
    check(verify().pass(),"known point-addition output");
    records.push_back({CCX,0,0,0});
    bool rejected=false;
    try { fixture(records,true); }
    catch (const std::runtime_error& e) {
        rejected=std::string_view(e.what()).find("aliased gate")!=std::string_view::npos;
    }
    check(rejected,"aliased CCX accepted");
    records.back()={X,none,none,none-1}; // A sparse wire must still contribute to Q.
    auto dirty=verify();
    check(!dirty.pass() && dirty.ancilla==1 && !dirty.classical,"dirty ancilla accepted");
    records.back()={Neg};
    auto phase=verify();
    check(!phase.pass() && phase.phase==1 && !phase.classical,"uncancelled phase accepted");
    records.back()={Z,none,none,0}; // 3G.x is odd.
    check(verify().phase==1,"uncancelled Z accepted");
    records.back()={X,none,none,256};
    auto wrong=verify();
    check(!wrong.pass() && wrong.classical==3 && !wrong.ancilla && !wrong.phase,
          "corrupted target_y accepted");
    records.back()={BitInvert,none,none,none,511};
    check(verify().offset==3,"changed offset accepted");
}
void self_test() {
    shake_test(); curve_test(); condition_test(); block_test(); abi_test();
    std::cout << "{\"verifier\":\"ecdsa_v1\",\"mode\":\"self-test\",\"status\":\"PASS\"}\n";
}
U positive(std::string_view s) {
    U n=0;
    auto parsed=std::from_chars(s.data(),s.data()+s.size(),n);
    check(parsed.ec==std::errc{} && parsed.ptr==s.data()+s.size() && n>0,
          "expected a positive decimal integer");
    return n;
}
} // namespace

int main(int argc,char **argv) {
    const std::string_view mode=argc>1 ? argv[1] : "";
    U shots=0,threads=8;
    try {
        if (mode=="--self-test") {
            check(argc==2,"unexpected self-test arguments");
            self_test();
            return 0;
        }
        bool equiv=mode=="--equiv-ops";
        check(equiv || mode=="--verify-ops",
              "use --self-test, --verify-ops PATH or --equiv-ops A B with --shots N --seed HEX [--threads T]");
        int start=equiv ? 4 : 3;
        check(argc>=start,"missing circuit path");
        std::vector<Byte> seed;
        bool set_threads=false;
        for (int i=start; i<argc; i+=2) {
            check(i+1<argc,"missing option value");
            std::string_view key=argv[i];
            if (key=="--shots" && !shots) shots=positive(argv[i+1]);
            else if (key=="--seed" && seed.empty()) seed=hexbytes(argv[i+1]);
            else if (key=="--threads" && !set_threads) { threads=positive(argv[i+1]); set_threads=true; }
            else throw std::runtime_error("unknown or repeated option");
        }
        check(shots && !seed.empty(),"--shots and --seed required");
        Circuit a(argv[2]);
        auto b=equiv ? std::make_unique<Circuit>(argv[3]) : nullptr;
        auto result=simulate(a,b.get(),shots,seed,threads);
        return report(a,b.get(),result,shots) ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "ecdsa_v1: " << error.what() << '\n';
        std::cout << "{\"verifier\":\"ecdsa_v1\",\"status\":\"FAIL\"";
        if (mode=="--verify-ops") {
            std::cout << ",\"shots\":" << shots << ",\"ops\":null,\"qubits\":null,\"bits\":null"
                         ",\"classical_mismatches\":null,\"offset_mismatches\":null"
                         ",\"phase_garbage_batches\":null,\"ancilla_garbage_batches\":null"
                         ",\"avg_toffoli\":null,\"toffoli_rounded\":null,\"score\":null";
        } else if (mode=="--equiv-ops") {
            std::cout << ",\"mode\":\"equiv-ops\",\"shots\":" << shots
                      << ",\"a\":null,\"b\":null,\"target_disagreements\":null,\"delta_b_minus_a\":null";
        }
        std::cout << "}\n";
        return 2;
    }
}
