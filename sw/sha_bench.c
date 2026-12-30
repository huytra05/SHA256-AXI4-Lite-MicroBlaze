/*
 * sha_bench.c, ban 2 | sha_soc tren Arty A7-35T | UART 115200 8N1
 * Chay MOT lan la du: ba thong diep mot block (CTRL=0x01), do tre AXI va thoi gian bam bay do dai.
 *
 * Cach dung: thay noi dung main.c bang file nay, Build, mo terminal 115200, Run.
 * KHONG can sua phan cung va KHONG can AXI Timer. Chay xong trong khoang mot giay, dong cuoi la "XONG".
 *
 * Dong ho: AXI UART Lite chay cung xung 100 MHz voi MicroBlaze. Moi bit dai 16 x 54 = 864 chu ky, moi ky tu
 * 10 bit = 8640 chu ky, va cac ky tu gui lien nhau khi hang doi phat con du lieu. Chuong trinh giu hang doi
 * day bang ky tu '\r' (khong hien tren man hinh) va dem so ky tu da roi hang doi. Phan le cua ky tu cuoi
 * duoc tinh bang so lan hoi trang thai. Thoi gian nap hang doi duoc do rieng va tru di.
 * Dong "32 lenh nop" la phep kiem tra: phai ra 32.00 chu ky.
 *
 * Ba cach bam tren cung bo xu ly:
 *   1. C truc tiep : viet dung theo FIPS 180-4, dung mang W[64].
 *   2. C toi uu    : trai 16 vong, W 16 tu, phep xoay bang srl/src va swaph.
 *   3. Khoi IP     : nap block, ra lenh, cho STATUS, doc HASH.
 */
#pragma GCC optimize ("O2")
#include <stdint.h>
#include <string.h>

typedef uint32_t u32_t;
typedef uint8_t  u8_t;

#define SHA_BASE  0x44A00000U
#define UART_BASE 0x40600000U
#define R32(a)    (*(volatile u32_t *)(uintptr_t)(a))
#define SHA_CTRL   R32(SHA_BASE + 0x00U)
#define SHA_STATUS R32(SHA_BASE + 0x04U)
#define SHA_BLOCK  ((volatile u32_t *)(uintptr_t)(SHA_BASE + 0x10U))
#define SHA_HASH   ((volatile u32_t *)(uintptr_t)(SHA_BASE + 0x50U))
#define UL_TX      R32(UART_BASE + 0x04U)
#define UL_STAT    R32(UART_BASE + 0x08U)
#define UL_CTRL    R32(UART_BASE + 0x0CU)
#define TX_EMPTY 4U
#define TX_FULL  8U
#define NOINLINE __attribute__((noinline))
#define INLINE   static inline __attribute__((always_inline))

/* ------------------------------------------------------------- UART */
static void tx(char c) { while (UL_STAT & TX_FULL) {} UL_TX = (u8_t)c; }
static void puts_(const char *s) { while (*s) tx(*s++); }
static void dec_w(u32_t n, int w)
{
    char b[10]; int i = 0;
    do { b[i++] = (char)('0' + n % 10U); n /= 10U; } while (n);
    while (w-- > i) tx(' ');
    while (i) tx(b[--i]);
}
static void hex8(u32_t n) { for (int i = 28; i >= 0; i -= 4) { u32_t d = n; for (int k = 0; k < i; ++k) d >>= 1; d &= 15U; tx((char)(d < 10U ? '0' + d : 'A' + d - 10U)); } }
/* In x/100 voi hai chu so thap phan. */
static void fix2(u32_t x, int w) { dec_w(x / 100U, w - 3); tx('.'); tx((char)('0' + x / 10U % 10U)); tx((char)('0' + x % 10U)); }
static void show(const char *name, u32_t v100) { puts_(name); fix2(v100, 0); }

/* ------------------------------------------- Dong ho dung bo phat UART */
#define CHAR_CYCLES 8640U
static u32_t pops;                 /* so ky tu da roi hang doi tu t = 0 */
static u32_t feeds;                /* so lan goi feed() trong phep do */
static u32_t dry, dry_total;       /* hang doi bi can: phep do khong dung duoc */
static u32_t c_null, c_poll, c_push;   /* 100 x chu ky: phan co dinh, mot lan feed(), mot lan them ky tu */

INLINE void feed(void)
{
    u32_t s = UL_STAT;
    ++feeds;
    if (s & TX_FULL) return;
    if (s & TX_EMPTY) dry = 1U;
    do { UL_TX = '\r'; ++pops; } while (!(UL_STAT & TX_FULL));
}
static NOINLINE void clock_start(void)
{
    while (!(UL_STAT & TX_EMPTY)) {}
    UL_TX = '\r';                      /* ky tu moc */
    while (!(UL_STAT & TX_EMPTY)) {}   /* ky tu moc roi hang doi: t = 0 */
    for (int i = 0; i < 16; ++i) UL_TX = '\r';
    pops = 0; feeds = 0; dry = 0;
}
/* 100 x chu ky tu clock_start() den clock_stop(), da tru chi phi cua chinh dong ho. */
static NOINLINE u32_t clock_stop(void)
{
    feed();
    u32_t k = pops, p = 0, f = 0;
    while (UL_STAT & TX_FULL) ++p;     /* den lan roi hang doi ke tiep */
    UL_TX = '\r';
    while (UL_STAT & TX_FULL) ++f;     /* mot ky tu tron ven */
    if (p > f) p = f;
    dry_total += dry;
    const u32_t t = (k + 1U) * (CHAR_CYCLES * 100U) - p * CHAR_CYCLES / f * 100U;
    const u32_t cost = c_null + k * c_push + (feeds - 1U) * c_poll;
    return t > cost ? t - cost : 0U;
}

/* --------------------------------------------------- Hang so SHA-256 */
static const u32_t K[64] = {
    0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
    0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
    0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
    0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
    0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
    0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
    0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
    0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U };
static const u32_t IV[8] = { 0x6a09e667U,0xbb67ae85U,0x3c6ef372U,0xa54ff53aU,
                             0x510e527fU,0x9b05688cU,0x1f83d9abU,0x5be0cd19U };

/* ------------------------------------------------ 1. C truc tiep */
#define ROTR(x,n) (((x) >> (n)) | ((x) << (32 - (n))))
static NOINLINE void block_direct(u32_t H[8], const u8_t *p)
{
    u32_t W[64], a, b, c, d, e, f, g, h;
    int t;
    for (t = 0; t < 16; t++)
        W[t] = ((u32_t)p[4*t] << 24) | ((u32_t)p[4*t+1] << 16) | ((u32_t)p[4*t+2] << 8) | p[4*t+3];
    for (t = 16; t < 64; t++) {
        u32_t s0 = ROTR(W[t-15], 7) ^ ROTR(W[t-15], 18) ^ (W[t-15] >> 3);
        u32_t s1 = ROTR(W[t-2], 17) ^ ROTR(W[t-2], 19) ^ (W[t-2] >> 10);
        W[t] = s1 + W[t-7] + s0 + W[t-16];
    }
    a = H[0]; b = H[1]; c = H[2]; d = H[3]; e = H[4]; f = H[5]; g = H[6]; h = H[7];
    for (t = 0; t < 64; t++) {
        u32_t S1 = ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25);
        u32_t ch = (e & f) ^ (~e & g);
        u32_t T1 = h + S1 + ch + K[t] + W[t];
        u32_t S0 = ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22);
        u32_t mj = (a & b) ^ (a & c) ^ (b & c);
        u32_t T2 = S0 + mj;
        h = g; g = f; f = e; e = d + T1; d = c; c = b; b = a; a = T1 + T2;
    }
    H[0] += a; H[1] += b; H[2] += c; H[3] += d; H[4] += e; H[5] += f; H[6] += g; H[7] += h;
}

/* ------------------------------------------------ 2. C toi uu
 * MicroBlaze trong sha_soc khong co barrel shifter. Xoay phai 1 bit ton hai lenh
 * (srl lay bit thap vao co nho, src dua co nho vao bit cao), swaph xoay 16 bit trong mot lenh.
 * S1(e) = R11(e ^ R14(e ^ R13(e))), S0(a) = R2(a ^ R11(a ^ R9(a))). */
#define A_R1 "srl r0,%0\n\tsrc %0,%0\n\t"
#define A_L1 "add %0,%0,%0\n\taddc %0,%0,r0\n\t"
#define A_SW "swaph %0,%0\n\t"
#define ROT(x, seq) __extension__({ u32_t y_ = (x); __asm__ (seq : "+r"(y_)); y_; })
#define R1(x)  ROT(x, A_R1)
#define R2(x)  ROT(x, A_R1 A_R1)
#define R4(x)  ROT(x, A_R1 A_R1 A_R1 A_R1)
#define R5(x)  ROT(x, A_R1 A_R1 A_R1 A_R1 A_R1)
#define SW16(x) ROT(x, A_SW)
#define R9(x)  ROT(x, A_SW A_L1 A_L1 A_L1 A_L1 A_L1 A_L1 A_L1)
#define R11(x) ROT(x, A_SW A_L1 A_L1 A_L1 A_L1 A_L1)
#define R13(x) ROT(x, A_SW A_L1 A_L1 A_L1)
#define R14(x) ROT(x, A_SW A_L1 A_L1)
#define BSWAP(x) __extension__({ u32_t y_; __asm__ ("swapb %0,%1" : "=r"(y_) : "r"(x)); y_; })
#define RND(a,b,c,d,e,f,g,h,i,w) do { \
    u32_t t1_ = R13(e) ^ (e); t1_ = R14(t1_) ^ (e); t1_ = R11(t1_); \
    t1_ += (h) + ((g) ^ ((e) & ((f) ^ (g)))) + k[i] + (w); \
    u32_t t2_ = R9(a) ^ (a); t2_ = R11(t2_) ^ (a); t2_ = R2(t2_); \
    (d) += t1_; (h) = t1_ + t2_ + (((a) & (b)) | ((c) & ((a) | (b)))); } while (0)
static inline __attribute__((always_inline)) u32_t sig0(u32_t x)
{ u32_t r2 = R2(x); return R5(r2) ^ SW16(r2) ^ (x >> 3); }
static inline __attribute__((always_inline)) u32_t sig1(u32_t x)
{ u32_t r1 = R1(x); return SW16(r1 ^ R2(r1)) ^ (x >> 10); }
#define EXP(i) (W[i] += sig1(W[((i)-2)&15]) + W[((i)-7)&15] + sig0(W[((i)-15)&15]))
#define LD(i)  (W[i] = BSWAP(q[i]))
#define RND8(i, X) \
    RND(a,b,c,d,e,f,g,h,(i)+0,X((i)+0)); RND(h,a,b,c,d,e,f,g,(i)+1,X((i)+1)); \
    RND(g,h,a,b,c,d,e,f,(i)+2,X((i)+2)); RND(f,g,h,a,b,c,d,e,(i)+3,X((i)+3)); \
    RND(e,f,g,h,a,b,c,d,(i)+4,X((i)+4)); RND(d,e,f,g,h,a,b,c,(i)+5,X((i)+5)); \
    RND(c,d,e,f,g,h,a,b,(i)+6,X((i)+6)); RND(b,c,d,e,f,g,h,a,(i)+7,X((i)+7))
static NOINLINE void block_opt(u32_t H[8], const u8_t *p)
{
    const u32_t *q = (const u32_t *)(const void *)p, *k = K;
    u32_t W[16], a = H[0], b = H[1], c = H[2], d = H[3], e = H[4], f = H[5], g = H[6], h = H[7];
    RND8(0, LD); RND8(8, LD);
    for (k = K + 16; k != K + 64; k += 16) { RND8(0, EXP); RND8(8, EXP); }
    H[0] += a; H[1] += b; H[2] += c; H[3] += d; H[4] += e; H[5] += f; H[6] += g; H[7] += h;
}

/* ------------------------------------------------ 3. Khoi IP */
INLINE void ip_load(const u8_t *p)
{
    const u32_t *q = (const u32_t *)(const void *)p;
    for (int i = 0; i < 16; i += 4) {
        SHA_BLOCK[i]   = BSWAP(q[i]);   SHA_BLOCK[i+1] = BSWAP(q[i+1]);
        SHA_BLOCK[i+2] = BSWAP(q[i+2]); SHA_BLOCK[i+3] = BSWAP(q[i+3]);
    }
}
/* Cach dong goi trong firmware kiem thu: ghep tung byte bang phep dich. */
static NOINLINE void ip_load_bytes(const u8_t *p)
{
    for (int i = 0; i < 16; ++i, p += 4)
        SHA_BLOCK[i] = ((u32_t)p[0] << 24) | ((u32_t)p[1] << 16) | ((u32_t)p[2] << 8) | p[3];
}
INLINE void ip_run(u32_t cmd, u32_t want) { SHA_CTRL = cmd; while (SHA_STATUS != want) {} }
INLINE void ip_digest(u32_t H[8]) { for (int i = 0; i < 8; ++i) H[i] = SHA_HASH[i]; }

/* ---------------- Bam ca thong diep, dung chung phan dem cho ba cach */
enum { M_DIRECT, M_OPT, M_IP };
static u32_t tail_w[32];
INLINE void hash_any(const int m, const u8_t *msg, u32_t len, u32_t H[8])
{
    u8_t *tail = (u8_t *)tail_w;
    const u32_t full = len >> 6, rest = len & 63U, tb = rest < 56U ? 1U : 2U, n = full + tb;
    memset(tail_w, 0, 64U * tb);
    memcpy(tail, msg + (len - rest), rest);
    tail[rest] = 0x80U;
    tail_w[16U * tb - 1U] = BSWAP(len << 3);        /* thong diep duoi 512 MB */
    if (m != M_IP) memcpy(H, IV, 32);
    for (u32_t i = 0; i < n; ++i) {
        const u8_t *p = i < full ? msg + (i << 6) : tail + ((i - full) << 6);
        if (m == M_IP) {
            const u32_t last = i + 1U == n;
            ip_load(p);
            ip_run((i ? 2U : 1U) | (last ? 0U : 4U), last ? 2U : 5U);
        } else {
            if (m == M_OPT) block_opt(H, p); else block_direct(H, p);
            feed();                                 /* mot block cham hon nhieu ky tu UART */
        }
    }
    if (m == M_IP) ip_digest(H);
}
static NOINLINE void hash_direct(const u8_t *p, u32_t n, u32_t H[8]) { hash_any(M_DIRECT, p, n, H); }
static NOINLINE void hash_opt(const u8_t *p, u32_t n, u32_t H[8])    { hash_any(M_OPT, p, n, H); }
static NOINLINE void hash_ip(const u8_t *p, u32_t n, u32_t H[8])     { hash_any(M_IP, p, n, H); }
typedef void (*hash_fn)(const u8_t *, u32_t, u32_t *);

/* ------------------------------------------------------ Cac phep do */
static u8_t msg[4096] __attribute__((aligned(4)));
static u32_t Hx[8];

/* Lap body: 16 lan trong moi vong; phan dieu khien vong lap la addik, bneid, nop. */
#define SPIN(name, rep, body) static NOINLINE void name(u32_t n) { u32_t t_; \
    __asm__ volatile ("1:\n\t.rept " rep "\n\t" body "\n\t.endr\n\taddik %0,%0,-1\n\tbneid %0,1b\n\tnop" \
                      : "+r"(n), "=&r"(t_) : "r"(Hx) : "memory"); }
SPIN(s_loop, "0", "nop")                                /* chi co addik, bneid, nop */
SPIN(s_nop16, "16", "nop")
SPIN(s_nop48, "48", "nop")
SPIN(s_brid, "16", "brid 8\n\tnop")                     /* nhay co khe tre, khe tre la nop */
SPIN(s_bri, "16", "bri 4")                              /* nhay khong khe tre */
SPIN(s_bnot, "16", "bnei r0,8")                         /* nhay co dieu kien, khong nhay */
SPIN(s_lwuse, "16", "lwi %1,%2,0\n\tadd %1,%1,%1")      /* dung ngay ket qua lw */
SPIN(s_sw, "16", "swi r0,%2,0")

/* Moi phep do: r lan x (n lan viec can do, roi mot lan feed). Tra ve 100 x chu ky cho mot lan. */
#define MEASURE(r, n, stmt) __extension__({ \
    clock_start(); \
    for (u32_t r_ = 0; r_ < (r); ++r_) { for (u32_t j_ = 0; j_ < (n); ++j_) { stmt; } feed(); } \
    (clock_stop() + (r) * (n) / 2U) / ((r) * (n)); })
static u32_t t_spin(void (*f)(u32_t), u32_t n)          /* 100 x chu ky cho mot vong cua f */
{
    clock_start();
    for (u32_t r = 0; r < 10U; ++r) { f(n); feed(); }
    return (clock_stop() + 5U * n) / (10U * n);
}
static u32_t sub(u32_t a, u32_t b) { return a > b ? a - b : 0U; }

static NOINLINE void calibrate(void)
{
    c_null = c_poll = c_push = 0U;
    u32_t s = 0U;
    for (int i = 0; i < 8; ++i) { clock_start(); s += clock_stop(); }
    c_null = s / 8U;
    /* Mot lan them ky tu = mot lan ghi UART + mot lan doc STATUS + vai lenh. Ghi 0 vao CTRL khong co tac dung phu. */
    clock_start();
    u32_t n = 500U;
    do { UL_CTRL = 0U; ++Hx[0]; } while (!(UL_STAT & 0x100U) && --n);
    c_push = clock_stop() / 500U;
    const u32_t loop = t_spin(s_loop, 5000U);
    clock_start();
    for (u32_t i = 0; i < 20000U; ++i) feed();
    feeds = 1U;
    c_poll = sub(clock_stop() / 20000U, loop);
}

/* --------------------------------------- Thong diep mot block, in tung buoc */
static int wait_done(void) { for (u32_t i = 0; i < 100000U; ++i) if (SHA_STATUS == 2U) return 1; return 0; }
static int one_block(const u8_t *p, u32_t len, const u32_t want[8])
{
    u8_t *b = (u8_t *)tail_w;
    u32_t ok = 0, bad = 0;
    memset(tail_w, 0, 64);
    memcpy(b, p, len);
    b[len] = 0x80U;
    tail_w[15] = BSWAP(len << 3);
    ip_load(b);
    for (int i = 0; i < 16; ++i) ok += SHA_BLOCK[i] == BSWAP(tail_w[i]);
    SHA_CTRL = 1U;
    const int done = wait_done();
    const u32_t st = SHA_STATUS;
    ip_digest(Hx);
    for (int i = 0; i < 8; ++i) bad += Hx[i] != want[i];
    puts_("  "); dec_w(len, 2); puts_(" byte | 1 block | doc lai BLOCK "); dec_w(ok, 0);
    puts_("/16 | CTRL=0x00000001 STATUS=0x"); hex8(st);
    puts_("\r\n     SHA256="); for (int i = 0; i < 8; ++i) hex8(Hx[i]);
    ok = done && !bad && ok == 16U;
    puts_(ok ? " PASS\r\n" : " FAIL\r\n");
    return (int)ok;
}
static int single_blocks(void)
{
    static const u32_t d0[8]  = { 0xE3B0C442U,0x98FC1C14U,0x9AFBF4C8U,0x996FB924U,0x27AE41E4U,0x649B934CU,0xA495991BU,0x7852B855U };
    static const u32_t d3[8]  = { 0xBA7816BFU,0x8F01CFEAU,0x414140DEU,0x5DAE2223U,0xB00361A3U,0x96177A9CU,0xB410FF61U,0xF20015ADU };
    static const u32_t d55[8] = { 0x463EB28EU,0x72F82E0AU,0x96C0A4CCU,0x53690C57U,0x1281131FU,0x672AA229U,0xE0D45AE5U,0x9B598B59U };
    u8_t up[55];
    for (u32_t i = 0; i < 55U; ++i) up[i] = (u8_t)i;
    int n = one_block(up, 0U, d0);
    n += one_block((const u8_t *)"abc", 3U, d3);
    n += one_block(up, 55U, d55);
    return n;
}
static u32_t check(hash_fn f)
{
    static const u32_t abc[8] = { 0xBA7816BFU,0x8F01CFEAU,0x414140DEU,0x5DAE2223U,0xB00361A3U,0x96177A9CU,0xB410FF61U,0xF20015ADU };
    static const u32_t mix[8] = { 0xB0CD427EU,0x4E022461U,0x7B851EC9U,0x22385B58U,0xD359E202U,0x7C1F9E40U,0xA22750C4U,0x07E1B4F1U };
    static const u32_t s[1] = { 0x00636261U };          /* "abc" */
    f((const u8_t *)s, 3U, Hx);
    u32_t ok = memcmp(Hx, abc, 32) == 0;
    f(msg, 4096U, Hx);
    ok &= memcmp(Hx, mix, 32) == 0;
    while (!(UL_STAT & TX_EMPTY)) {}
    puts_(ok ? "DUNG" : "SAI");
    return ok;
}

int main(void)
{
    static const u32_t len[7]  = { 55U, 119U, 247U, 512U, 1024U, 2048U, 4096U };
    static const u32_t r_sw[7] = { 50U, 25U, 12U, 6U, 3U, 2U, 1U }, r_op[7] = { 128U, 64U, 32U, 14U, 8U, 4U, 2U };
    static const u32_t n_ip[7] = { 32U, 20U, 12U, 6U, 4U, 2U, 1U };
    for (u32_t k = 0; k < sizeof msg; ++k) msg[k] = (u8_t)(37U * k + 11U + (k >> 8));

    puts_("\r\n\r\nSHA-256 | sha_soc | Arty A7-35T | 100 MHz | do toc do, ban 2\r\n");
    /* Lan chay truoc co the dung giua mot thong diep nhieu block: gui mot block cuoi de ve DONE. */
    if (SHA_STATUS == 5U) { SHA_CTRL = 2U; (void)wait_done(); }
    puts_("[1] Thong diep mot block\r\n");
    const int n1 = single_blocks();
    puts_("  Ket qua: "); dec_w((u32_t)n1, 0); puts_("/3\r\n");

    puts_("[2] Digest cua ba cach bam (abc va 4096 byte): C truc tiep "); check(hash_direct);
    puts_(" | C toi uu "); check(hash_opt);
    puts_(" | Khoi IP "); check(hash_ip); puts_("\r\n");

    calibrate();
    const u32_t n16 = t_spin(s_nop16, 2000U), n48 = t_spin(s_nop48, 1000U), lp = t_spin(s_loop, 5000U);
    const u32_t brid = sub(t_spin(s_brid, 1000U), lp) / 16U, bri = sub(t_spin(s_bri, 1000U), lp) / 16U;
    const u32_t bnot = sub(t_spin(s_bnot, 2000U), lp) / 16U, lwu = sub(t_spin(s_lwuse, 1000U), lp) / 16U, sw = sub(t_spin(s_sw, 2000U), lp) / 16U;
    const u32_t w = sub(MEASURE(200U, 64U, ({ volatile u32_t *b = SHA_BLOCK; b[0]=j_; b[1]=j_; b[2]=j_; b[3]=j_; b[4]=j_; b[5]=j_; b[6]=j_; b[7]=j_;
                            b[8]=j_; b[9]=j_; b[10]=j_; b[11]=j_; b[12]=j_; b[13]=j_; b[14]=j_; b[15]=j_; })), lp) / 16U;
    const u32_t r = sub(MEASURE(200U, 64U, ({ volatile u32_t *b = SHA_BLOCK; (void)b[0]; (void)b[1]; (void)b[2]; (void)b[3]; (void)b[4]; (void)b[5]; (void)b[6]; (void)b[7];
                            (void)b[8]; (void)b[9]; (void)b[10]; (void)b[11]; (void)b[12]; (void)b[13]; (void)b[14]; (void)b[15]; })), lp) / 16U;
    const u32_t ls = sub(MEASURE(40U, 64U, ip_load(msg)), lp), lb = sub(MEASURE(40U, 24U, ip_load_bytes(msg)), lp);
    const u32_t cw = sub(MEASURE(40U, 200U, ip_run(1U, 2U)), lp), dg = sub(MEASURE(40U, 100U, ip_digest(Hx)), lp);
    while (!(UL_STAT & TX_EMPTY)) {}
    show("[3] Dong ho: 32 lenh nop = ", sub(n48, n16)); puts_(" chu ky (phai la 32.00)\r\n");
    show("    Lenh (chu ky): vong lap ", lp); show(" | brid+nop ", brid); show(" | bri ", bri);
    show(" | khong nhay ", bnot); show(" | lw+dung ngay ", lwu); show(" | sw ", sw);
    show("\r\n    AXI (chu ky): ghi thanh ghi IP ", w); show(" | doc thanh ghi IP ", r);
    show(" | feed ", c_poll); show(" | day ", c_push);
    show("\r\n    Khoi IP (chu ky): nap block swapb ", ls); show(" | nap block tung byte ", lb);
    show(" | ra lenh va cho ", cw); show(" | doc digest ", dg);

    puts_("\r\n[4] Chu ky cho mot thong diep (chia 100 ra micro giay)\r\n");
    puts_("  byte block    C truc tiep       C toi uu        Khoi IP   lan(1)   lan(2)\r\n");
    for (int i = 0; i < 7; ++i) {
        const u32_t a = MEASURE(r_sw[i], 1U, hash_direct(msg, len[i], Hx));
        const u32_t b = MEASURE(r_op[i], 1U, hash_opt(msg, len[i], Hx));
        const u32_t d = MEASURE(25U, n_ip[i], hash_ip(msg, len[i], Hx));
        while (!(UL_STAT & TX_EMPTY)) {}
        dec_w(len[i], 6); dec_w((len[i] + 72U) >> 6, 6);
        fix2(a, 15); fix2(b, 15); fix2(d, 15);
        fix2(a / (d / 100U), 9); fix2(b / (d / 100U), 9); puts_("\r\n");
    }
    puts_("  lan(1) = C truc tiep / IP, lan(2) = C toi uu / IP\r\nXONG. So phep do bi can hang doi: ");
    dec_w(dry_total, 0); puts_(" (phai la 0)\r\n");
    for (;;) {}
}
