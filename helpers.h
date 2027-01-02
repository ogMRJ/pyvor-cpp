#pragma once
#include <string>
static const char* SCALAR_HELPERS = R"PYVORHELP(
#if defined(__GNUC__) || defined(__clang__)
typedef double pv_f64x2 __attribute__((vector_size(16)));
#else
typedef double pv_f64x2[2];
#endif
static inline void pv_simd_vadd(const double* a, const double* b, double* r, int64_t n) {
#if defined(__GNUC__) || defined(__clang__)
    int64_t i = 0;
    for (; i + 2 <= n; i += 2) {
        pv_f64x2 va, vb, vr;
        __builtin_memcpy(&va, a + i, sizeof va);
        __builtin_memcpy(&vb, b + i, sizeof vb);
        vr = va + vb;
        __builtin_memcpy(r + i, &vr, sizeof vr);
    }
    for (; i < n; i++) r[i] = a[i] + b[i];
#else
    for (int64_t i = 0; i < n; i++) r[i] = a[i] + b[i];
#endif
}
static inline void pv_simd_vmul(const double* a, const double* b, double* r, int64_t n) {
#if defined(__GNUC__) || defined(__clang__)
    int64_t i = 0;
    for (; i + 2 <= n; i += 2) {
        pv_f64x2 va, vb, vr;
        __builtin_memcpy(&va, a + i, sizeof va);
        __builtin_memcpy(&vb, b + i, sizeof vb);
        vr = va * vb;
        __builtin_memcpy(r + i, &vr, sizeof vr);
    }
    for (; i < n; i++) r[i] = a[i] * b[i];
#else
    for (int64_t i = 0; i < n; i++) r[i] = a[i] * b[i];
#endif
}
static inline void pv_simd_vadd_scalar(const double* a, double s, double* r, int64_t n) {
#if defined(__GNUC__) || defined(__clang__)
    int64_t i = 0;
    pv_f64x2 vs = {s, s};
    for (; i + 2 <= n; i += 2) {
        pv_f64x2 va, vr;
        __builtin_memcpy(&va, a + i, sizeof va);
        vr = va + vs;
        __builtin_memcpy(r + i, &vr, sizeof vr);
    }
    for (; i < n; i++) r[i] = a[i] + s;
#else
    for (int64_t i = 0; i < n; i++) r[i] = a[i] + s;
#endif
}
static inline void pv_simd_vmul_scalar(const double* a, double s, double* r, int64_t n) {
#if defined(__GNUC__) || defined(__clang__)
    int64_t i = 0;
    pv_f64x2 vs = {s, s};
    for (; i + 2 <= n; i += 2) {
        pv_f64x2 va, vr;
        __builtin_memcpy(&va, a + i, sizeof va);
        vr = va * vs;
        __builtin_memcpy(r + i, &vr, sizeof vr);
    }
    for (; i < n; i++) r[i] = a[i] * s;
#else
    for (int64_t i = 0; i < n; i++) r[i] = a[i] * s;
#endif
}
static inline double pv_simd_vdot(const double* a, const double* b, int64_t n) {
    double s = 0.0;
#if defined(__GNUC__) || defined(__clang__)
    pv_f64x2 acc = {0.0, 0.0};
    int64_t i = 0;
    for (; i + 2 <= n; i += 2) {
        pv_f64x2 va, vb;
        __builtin_memcpy(&va, a + i, sizeof va);
        __builtin_memcpy(&vb, b + i, sizeof vb);
        acc += va * vb;
    }
    double lanes[2];
    __builtin_memcpy(lanes, &acc, sizeof acc);
    s = lanes[0] + lanes[1];
    for (; i < n; i++) s += a[i] * b[i];
#else
    for (int64_t i = 0; i < n; i++) s += a[i] * b[i];
#endif
    return s;
}
#define PV_STR_MAGIC ((int64_t)0x5056535452524343LL)
static PvStr pv_str_alloc(int64_t n) {
    char* base = (char*)malloc((size_t)n + 17);
    int64_t* hdr = (int64_t*)base;
    hdr[0] = 1; hdr[1] = PV_STR_MAGIC;
    PvStr s; s.p = base + 16; s.n = n; s.owned = 1;
    s.p[n] = '\0';
    return s;
}
static int pv_str_is_owned(PvStr s) {
    return s.owned && s.p && ((int64_t*)s.p)[-1] == PV_STR_MAGIC;
}
static void pv_str_incref(PvStr s) { if (pv_str_is_owned(s)) ((int64_t*)s.p)[-2]++; }
static PvStr pv_str_retain(PvStr s) { pv_str_incref(s); return s; }
static const char* pv_error_kind_name(void) {
#ifdef __wasi__
    return "Runtime";
#else
    const char* m = pv_error_msg ? pv_error_msg : "";
    if (strstr(m, "overflow")) return "Overflow";
    if (strstr(m, "division by zero") || strstr(m, "modulo by zero")) return "DivZero";
    if (strstr(m, "assert")) return "Assert";
    if (strstr(m, "cannot open file")) return "Io";
    if (strstr(m, "out of range") || strstr(m, "not found") || strstr(m, "empty list") ||
        strstr(m, "step cannot be zero") || strstr(m, "index")) return "Bounds";
    return "Runtime";
#endif
}
static void pv_str_decref(PvStr s) {
    if (!pv_str_is_owned(s)) return;
    int64_t* hdr = (int64_t*)s.p;
    if (--hdr[-2] <= 0) free((char*)hdr - 16);
}
static PvStr pv_scopy(const char* p, int64_t n) {
    PvStr s = pv_str_alloc(n);
    if (n > 0 && p) memcpy(s.p, p, (size_t)n);
    return s;
}
static PvStr pv_slit(const char* p) { return pv_scopy(p, (int64_t)strlen(p)); }
static PvStr pv_scat(PvStr a, PvStr b) {
    PvStr s = pv_str_alloc(a.n + b.n);
    if (a.n > 0 && a.p) memcpy(s.p, a.p, (size_t)a.n);
    if (b.n > 0 && b.p) memcpy(s.p + a.n, b.p, (size_t)b.n);
    s.p[s.n] = '\0';
    return s;
}
static int pv_scmp(PvStr a, PvStr b) {
    int64_t m = a.n < b.n ? a.n : b.n;
    int c = m > 0 ? memcmp(a.p, b.p, (size_t)m) : 0;
    if (c) return c;
    return a.n < b.n ? -1 : (a.n > b.n ? 1 : 0);
}
static int pv_sidx(PvStr s, int64_t i) {
    if (i < 0) i += s.n;
    if (i < 0 || i >= s.n) pv_bounds_fail("string index out of range");
    return (unsigned char)s.p[i];
}
static PvStr pv_sidx_str(PvStr s, int64_t i) {
    PvStr r = pv_str_alloc(1);
    r.p[0] = (char)pv_sidx(s, i); r.p[1] = '\0';
    return r;
}
static PvStr pv_supper(PvStr s) {
    PvStr r = pv_scopy(s.p, s.n);
    for (int64_t i = 0; i < r.n; i++) r.p[i] = (char)toupper((unsigned char)r.p[i]);
    return r;
}
static PvStr pv_slower(PvStr s) {
    PvStr r = pv_scopy(s.p, s.n);
    for (int64_t i = 0; i < r.n; i++) r.p[i] = (char)tolower((unsigned char)r.p[i]);
    return r;
}
static int pv_is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
static PvStr pv_sstrip(PvStr s) {
    int64_t a = 0, b = s.n;
    while (a < b && pv_is_space(s.p[a])) a++;
    while (b > a && pv_is_space(s.p[b - 1])) b--;
    return pv_scopy(s.p + a, b - a);
}
static PvStr pv_sreplace(PvStr s, PvStr oldv, PvStr newv) {
    if (oldv.n == 0) return pv_scopy(s.p, s.n);
    int64_t count = 0;
    for (int64_t i = 0; i + oldv.n <= s.n; ) {
        if (memcmp(s.p + i, oldv.p, (size_t)oldv.n) == 0) { count++; i += oldv.n; }
        else i++;
    }
    PvStr r = pv_str_alloc(s.n + count * (newv.n - oldv.n));
    int64_t w = 0;
    for (int64_t i = 0; i < s.n; ) {
        if (i + oldv.n <= s.n && memcmp(s.p + i, oldv.p, (size_t)oldv.n) == 0) {
            if (newv.n > 0) memcpy(r.p + w, newv.p, (size_t)newv.n);
            w += newv.n; i += oldv.n;
        } else r.p[w++] = s.p[i++];
    }
    r.p[w] = '\0'; r.n = w;
    return r;
}
static PvVec_str pv_ssplit(PvStr s, PvStr sep);
static PvStr pv_sjoin(PvStr sep, PvVec_str xs);
static int64_t pv_to_i64(PvStr s) {
    char* tmp = (char*)malloc((size_t)s.n + 1);
    if (s.n > 0) memcpy(tmp, s.p, (size_t)s.n);
    tmp[s.n] = '\0';
    int64_t v = (int64_t)strtoll(tmp, NULL, 10);
    free(tmp);
    return v;
}
static double pv_to_f64(PvStr s) {
    char* tmp = (char*)malloc((size_t)s.n + 1);
    if (s.n > 0) memcpy(tmp, s.p, (size_t)s.n);
    tmp[s.n] = '\0';
    double v = strtod(tmp, NULL);
    free(tmp);
    return v;
}
static PvStr pv_read_line(void) {
#ifdef _WIN32
    /* MinGW-w64 has no POSIX getline: read byte-wise instead. */
    char* buf = NULL; size_t cap = 0, got = 0; int ch;
    while ((ch = fgetc(stdin)) != EOF) {
        if (got + 1 >= cap) { cap = cap ? cap * 2 : 128; buf = (char*)realloc(buf, cap); }
        buf[got++] = (char)ch;
        if (ch == '\n') break;
    }
    if (got == 0) { free(buf); return (PvStr){0,0}; }
    while (got > 0 && (buf[got - 1] == '\n' || buf[got - 1] == '\r')) got--;
    PvStr s = pv_scopy(buf, (int64_t)got);
    free(buf);
    return s;
#else
    char* buf = NULL; size_t cap = 0;
    ssize_t got = getline(&buf, &cap, stdin);
    if (got < 0) { free(buf); return (PvStr){0,0}; }
    while (got > 0 && (buf[got - 1] == '\n' || buf[got - 1] == '\r')) got--;
    PvStr s = pv_scopy(buf, got);
    free(buf);
    return s;
#endif
}
static PvStr pv_i64_str(int64_t x) {
    char tmp[32];
    snprintf(tmp, sizeof tmp, "%lld", (long long)x);
    return pv_slit(tmp);
}
static PvStr pv_f64_str(double x) {
    char tmp[80];
    snprintf(tmp, sizeof tmp, "%.15g", x);
    if (isfinite(x) && !strchr(tmp, '.') && !strchr(tmp, 'e') && !strchr(tmp, 'E')) {
        size_t l = strlen(tmp);
        if (l + 2 < sizeof tmp) { tmp[l] = '.'; tmp[l + 1] = '0'; tmp[l + 2] = '\0'; }
    }
    return pv_slit(tmp);
}
static void pv_print_i64(int64_t x) { printf("%lld", (long long)x); }
static void pv_print_f64(double x) { PvStr s = pv_f64_str(x); if (s.n > 0) fwrite(s.p, 1, (size_t)s.n, stdout); }
static void pv_print_bool(int64_t x) { fputs(x ? "True" : "False", stdout); }
static void pv_print_str(PvStr s) { if (s.n > 0 && s.p) fwrite(s.p, 1, (size_t)s.n, stdout); }
static void pv_print_thread(int64_t x) { pv_print_i64(x); }
static PvStr pv_tostr_thread(int64_t x) { return pv_i64_str(x); }
static PvStr pv_tostr_i64(int64_t x) { return pv_i64_str(x); }
static PvStr pv_tostr_f64(double x) { return pv_f64_str(x); }
static PvStr pv_tostr_bool(int64_t x) { return x ? (PvStr){"True", 4} : (PvStr){"False", 5}; }
static PvStr pv_tostr_str(PvStr s) { return s; }
static inline int64_t pv_abs_i64(int64_t a) { if (a == INT64_MIN) pv_bounds_fail("integer overflow in 'abs'"); return a >= 0 ? a : -a; }
static inline int64_t pv_add_i64(int64_t a, int64_t b) { int64_t r; if (__builtin_add_overflow(a, b, &r)) pv_bounds_fail("integer overflow in '+'"); return r; }
static inline int64_t pv_sub_i64(int64_t a, int64_t b) { int64_t r; if (__builtin_sub_overflow(a, b, &r)) pv_bounds_fail("integer overflow in '-'"); return r; }
static inline int64_t pv_mul_i64(int64_t a, int64_t b) { int64_t r; if (__builtin_mul_overflow(a, b, &r)) pv_bounds_fail("integer overflow in '*'"); return r; }
static inline int64_t pv_neg_i64(int64_t a) { int64_t r; if (__builtin_sub_overflow((int64_t)0, a, &r)) pv_bounds_fail("integer overflow in unary '-'"); return r; }
static int64_t pv_idiv_floor(int64_t a, int64_t b) {
    if (b == 0) pv_bounds_fail("integer division by zero");
    if (a == INT64_MIN && b == -1) pv_bounds_fail("integer overflow in '/'");
    int64_t q = a / b, r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) q--;
    return q;
}
static int64_t pv_imod_floor(int64_t a, int64_t b) {
    if (b == 0) pv_bounds_fail("integer modulo by zero");
    if (a == INT64_MIN && b == -1) pv_bounds_fail("integer overflow in '%'");
    int64_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}
static double pv_fdiv_floor(double a, double b) { return floor(a / b); }
static double pv_fmod_floor(double a, double b) {
    double r = fmod(a, b);
    if (r != 0 && ((r < 0) != (b < 0))) r += b;
    return r;
}
static char* pv_cstr(PvStr s) {
    char* p = (char*)malloc((size_t)s.n + 1);
    if (s.n > 0 && s.p) memcpy(p, s.p, (size_t)s.n);
    p[s.n] = '\0';
    return p;
}
static PvStr pv_json_quote(PvStr s) {
    char* out = (char*)malloc((size_t)s.n * 6 + 3);
    int64_t w = 0;
    out[w++] = '"';
    for (int64_t i = 0; i < s.n; i++) {
        unsigned char c = (unsigned char)s.p[i];
        if (c == '"') { out[w++] = '\\'; out[w++] = '"'; }
        else if (c == '\\') { out[w++] = '\\'; out[w++] = '\\'; }
        else if (c == '\n') { out[w++] = '\\'; out[w++] = 'n'; }
        else if (c == '\r') { out[w++] = '\\'; out[w++] = 'r'; }
        else if (c == '\t') { out[w++] = '\\'; out[w++] = 't'; }
        else if (c < 0x20) { w += (int64_t)snprintf(out + w, 7, "\\u%04x", c); }
        else out[w++] = (char)c;
    }
    out[w++] = '"'; out[w] = '\0';
    PvStr r = pv_scopy(out, w);
    free(out);
    return r;
}
static PvStr pv_json_encode_str_list(PvVec_str xs) {
    PvStr r = (PvStr){"[", 1};
    for (int64_t i = 0; i < xs.n; i++) {
        if (i) r = pv_scat(r, (PvStr){", ", 2});
        r = pv_scat(r, pv_json_quote(xs.d[i]));
    }
    return pv_scat(r, (PvStr){"]", 1});
}
static const char pv_b64tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static PvStr pv_b64_encode(PvStr s) {
    int64_t olen = ((s.n + 2) / 3) * 4;
    PvStr r = pv_str_alloc(olen);
    int64_t w = 0;
    for (int64_t i = 0; i < s.n; i += 3) {
        int rem = (int)(s.n - i);
        unsigned int v = ((unsigned int)(unsigned char)s.p[i]) << 16;
        if (rem > 1) v |= ((unsigned int)(unsigned char)s.p[i + 1]) << 8;
        if (rem > 2) v |= (unsigned int)(unsigned char)s.p[i + 2];
        r.p[w++] = pv_b64tab[(v >> 18) & 63];
        r.p[w++] = pv_b64tab[(v >> 12) & 63];
        r.p[w++] = rem > 1 ? pv_b64tab[(v >> 6) & 63] : '=';
        r.p[w++] = rem > 2 ? pv_b64tab[v & 63] : '=';
    }
    r.p[w] = '\0'; r.n = w;
    return r;
}
static int pv_b64val(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
static PvStr pv_b64_decode(PvStr s) {
    char* out = (char*)malloc((size_t)s.n + 1);
    int64_t w = 0;
    unsigned int acc = 0;
    int nbits = 0;
    for (int64_t i = 0; i < s.n; i++) {
        unsigned char c = (unsigned char)s.p[i];
        if (c == '=' || c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        int v = pv_b64val(c);
        if (v < 0) { free(out); return pv_scopy("", 0); }
        acc = (acc << 6) | (unsigned int)v;
        nbits += 6;
        if (nbits >= 8) { nbits -= 8; out[w++] = (char)((acc >> nbits) & 255); }
    }
    out[w] = '\0';
    PvStr r = pv_scopy(out, w);
    free(out);
    return r;
}
static PvStr pv_srepeat(PvStr s, int64_t n) {
    if (n <= 0 || s.n == 0) return pv_scopy("", 0);
    PvStr r = pv_str_alloc(s.n * n);
    memcpy(r.p, s.p, (size_t)s.n);
    int64_t filled = s.n;
    while (filled < r.n) {
        int64_t chunk = filled < r.n - filled ? filled : r.n - filled;
        memcpy(r.p + filled, r.p, (size_t)chunk);
        filled += chunk;
    }
    r.p[r.n] = '\0';
    return r;
}
static PvStr pv_sreverse(PvStr s) {
    PvStr r = pv_scopy(s.p, s.n);
    for (int64_t i = 0, j = s.n - 1; i < j; i++, j--) { char t = r.p[i]; r.p[i] = r.p[j]; r.p[j] = t; }
    return r;
}
static int pv_scontains(PvStr s, PvStr sub) {
    if (sub.n == 0) return 1;
    if (sub.n > s.n) return 0;
    if (sub.n == 1) return memchr(s.p, sub.p[0], (size_t)s.n) != NULL;
    for (int64_t i = 0; i + sub.n <= s.n; i++)
        if (memcmp(s.p + i, sub.p, (size_t)sub.n) == 0) return 1;
    return 0;
}
static int pv_sstartswith(PvStr s, PvStr pre) {
    return pre.n <= s.n && (pre.n == 0 || memcmp(s.p, pre.p, (size_t)pre.n) == 0);
}
static int pv_sendswith(PvStr s, PvStr suf) {
    return suf.n <= s.n && (suf.n == 0 || memcmp(s.p + s.n - suf.n, suf.p, (size_t)suf.n) == 0);
}
static int64_t pv_scount(PvStr s, PvStr sub) {
    if (sub.n == 0) return 0;
    if (sub.n == 1) {
        /* Plain byte loop: gcc/clang auto-vectorize this reduction, while
           per-hit memchr calls dominate when matches are dense. */
        int64_t cnt = 0;
        unsigned char c = (unsigned char)sub.p[0];
        for (int64_t i = 0; i < s.n; i++) cnt += ((unsigned char)s.p[i] == c);
        return cnt;
    }
    int64_t cnt = 0;
    for (int64_t i = 0; i + sub.n <= s.n; ) {
        if (memcmp(s.p + i, sub.p, (size_t)sub.n) == 0) { cnt++; i += sub.n; }
        else i++;
    }
    return cnt;
}
static uint64_t pv_fnv1a(PvStr s) {
    uint64_t h = 1469598103934665603ULL;
    for (int64_t i = 0; i < s.n; i++) { h ^= (uint64_t)(unsigned char)s.p[i]; h *= 1099511628211ULL; }
    return h;
}
static int64_t pv_popcount64(int64_t x) {
    uint64_t v = (uint64_t)x;
    int64_t c = 0;
    while (v) { c += (int64_t)(v & 1ULL); v >>= 1; }
    return c;
}
static uint64_t pv_rand_state = 88172645463325252ULL;
static uint64_t pv_rand_next(void) {
    uint64_t x = pv_rand_state;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    pv_rand_state = x;
    return x * 2685821657736338717ULL;
}
static void pv_rand_seed(int64_t s) {
    pv_rand_state = s == 0 ? 88172645463325252ULL : (uint64_t)s * 2685821657736338717ULL + 1ULL;
}
static int64_t pv_rand_range(int64_t lo, int64_t hi) {
    if (hi <= lo) return lo;
    uint64_t span = (uint64_t)(hi - lo) + 1ULL;
    return lo + (int64_t)(pv_rand_next() % span);
}
static int64_t pv_rand_below(int64_t n) {
    if (n <= 0) return 0;
    return (int64_t)(pv_rand_next() % (uint64_t)n);
}
static double pv_rand_float(void) {
    return (double)(pv_rand_next() >> 11) * (1.0 / 9007199254740992.0);
}
static double pv_now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}
static void pv_sleep_seconds(double s) {
    if (s <= 0) return;
    struct timespec ts;
    ts.tv_sec = (time_t)s;
    ts.tv_nsec = (long)((s - (double)ts.tv_sec) * 1e9);
    nanosleep(&ts, NULL);
}
static PvStr pv_getenv_str(PvStr name) {
    const char* v = getenv(pv_cstr(name));
    return v ? pv_slit(v) : pv_scopy("", 0);
}
static void pv_setenv_str(PvStr name, PvStr val) {
#ifdef _WIN32
    (void)_putenv_s(pv_cstr(name), pv_cstr(val));
#else
    setenv(pv_cstr(name), pv_cstr(val), 1);
#endif
}
static PvStr pv_cwd_str(void) {
    char buf[4096];
    return getcwd(buf, sizeof buf) ? pv_slit(buf) : pv_scopy("", 0);
}
static int64_t pv_system_str(PvStr cmd) {
#if defined(__wasi__)
    (void)cmd;
    return -1;
#elif defined(_WIN32)
    return (int64_t)system(pv_cstr(cmd));
#else
    int rc = system(pv_cstr(cmd));
    return WIFEXITED(rc) ? (int64_t)WEXITSTATUS(rc) : -1;
#endif
}
static PvStr pv_read_text_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "Pyvor runtime error: cannot open file for reading\n"); abort(); }
    size_t cap = 4096, len = 0;
    char* buf = (char*)malloc(cap);
    for (;;) {
        if (len == cap) { cap *= 2; buf = (char*)realloc(buf, cap); }
        size_t got = fread(buf + len, 1, cap - len, f);
        if (got == 0) break;
        len += got;
    }
    fclose(f);
    PvStr r = pv_scopy(buf, (int64_t)len);
    free(buf);
    return r;
}
static int pv_write_text_file(const char* path, PvStr content) {
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    size_t wrote = content.n > 0 ? fwrite(content.p, 1, (size_t)content.n, f) : 0;
    int ok = fclose(f) == 0 && wrote == (size_t)content.n;
    return ok;
}
static int pv_path_exists(const char* path) { return access(path, F_OK) == 0; }
static double pv_clock_seconds(void) {
#ifdef _WIN32
    static int64_t freq = 0;
    if (!freq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); freq = f.QuadPart; }
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)freq;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}
static void pv_log_line(const char* level, PvStr s) {
    fprintf(stderr, "[%s] ", level);
    if (s.n > 0 && s.p) fwrite(s.p, 1, (size_t)s.n, stderr);
    fputc('\n', stderr);
}
static void pv_sb_push(PvBuilder* b, PvStr s) {
    if (s.n <= 0) return;
    if (b->n + s.n > b->cap) {
        int64_t nc = b->cap ? b->cap * 2 : 64;
        while (nc < b->n + s.n) nc *= 2;
        b->p = (char*)realloc(b->p, (size_t)nc);
        b->cap = nc;
    }
    memcpy(b->p + b->n, s.p, (size_t)s.n);
    b->n += s.n;
}
static PvStr pv_sb_build(PvBuilder b) { return pv_scopy(b.p ? b.p : "", b.n); }
static PvBuilder pv_sb_clone(PvBuilder b) { PvBuilder r; r.n = b.n; r.cap = b.n; r.p = NULL; if (b.n > 0) { r.p = (char*)malloc((size_t)b.n); memcpy(r.p, b.p, (size_t)b.n); } return r; }
static void pv_print_builder(PvBuilder b) { if (b.n > 0 && b.p) fwrite(b.p, 1, (size_t)b.n, stdout); }
static PvStr pv_tostr_builder(PvBuilder b) { return pv_sb_build(b); }
static PvVec_str pv_os_args(void) {
    PvVec_str v; v.d = NULL; v.n = 0; v.cap = 0;
    for (int i = 1; i < pv_argc; i++) pv_vec_str_push(&v, pv_slit(pv_argv[i]));
    return v;
}
#ifdef _WIN32
typedef SOCKET pv_sock_t;
static int pv_net_ready(void) {
    static int done = 0;
    if (!done) { WSADATA wsa; if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 0; done = 1; }
    return 1;
}
#define pv_popen _popen
#define pv_pclose _pclose
#else
typedef int pv_sock_t;
static int pv_net_ready(void) { return 1; }
#define pv_popen popen
#define pv_pclose pclose
#endif
static void pv_http_check_url(const char* u) {
    if (!u || !*u) pv_bounds_fail("http: empty URL");
#ifdef _WIN32
    if (strchr(u, '"') || strchr(u, '%') || strchr(u, '\n') || strchr(u, '\r'))
        pv_bounds_fail("http: URL contains a character not allowed on Windows");
#else
    if (strchr(u, 39) || strchr(u, '\n') || strchr(u, '\r'))
        pv_bounds_fail("http: URL contains a quote or newline");
#endif
}
static PvStr pv_http_fetch(const char* url, int status_only) {
#ifdef __wasi__
    (void)url; (void)status_only;
    pv_bounds_fail("http module is not available on the WASI target (native only)");
    return pv_scopy("", 0);
#else
    pv_http_check_url(url);
    char* cmd = (char*)malloc(strlen(url) + 160);
    if (!cmd) pv_bounds_fail("http: out of memory");
#ifdef _WIN32
    if (status_only)
        sprintf(cmd, "curl -sL --max-time 30 -o NUL -w \"%%{http_code}\" \"%s\"", url);
    else
        sprintf(cmd, "curl -sL --max-time 30 -A \"PyvorBrowser/0.1\" \"%s\"", url);
#else
    if (status_only)
        sprintf(cmd, "curl -sL --max-time 30 -o /dev/null -w \"%%{http_code}\" '%s'", url);
    else
        sprintf(cmd, "curl -sL --max-time 30 -A \"PyvorBrowser/0.1\" '%s'", url);
#endif
    FILE* f = pv_popen(cmd, "r");
    free(cmd);
    if (!f) pv_bounds_fail("http.get/status requires curl on PATH");
    char* buf = NULL; size_t cap = 0, len = 0; char chunk[8192]; size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (len + got + 1 > cap) { cap = (len + got) * 2 + 8192; buf = (char*)realloc(buf, cap); }
        memcpy(buf + len, chunk, got); len += got;
    }
    pv_pclose(f);
    PvStr s = pv_scopy(buf ? buf : "", (int64_t)len);
    free(buf);
    return s;
#endif
}
static PvStr pv_http_get(PvStr url) { return pv_http_fetch(pv_cstr(url), 0); }
static int64_t pv_http_status(PvStr url) {
    PvStr s = pv_http_fetch(pv_cstr(url), 1);
    char* t = pv_cstr(s);
    int64_t code = (int64_t)atoi(t);
    free(t);
    return code;
}
static int64_t pv_net_listen(int64_t port) {
#ifdef __wasi__
    (void)port; pv_bounds_fail("net module is not available on the WASI target (native only)"); return -1;
#else
    if (!pv_net_ready()) return -1;
    pv_sock_t s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == (pv_sock_t)-1) return -1;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(s, (struct sockaddr*)&addr, sizeof addr) != 0 || listen(s, 16) != 0) {
#ifdef _WIN32
        closesocket(s);
#else
        close(s);
#endif
        return -1;
    }
    return (int64_t)s;
#endif
}
static int64_t pv_net_accept(int64_t fd) {
#ifdef __wasi__
    (void)fd; return -1;
#else
    pv_sock_t s = accept((pv_sock_t)fd, NULL, NULL);
    return (int64_t)s;
#endif
}
static PvStr pv_net_read(int64_t fd, int64_t maxbytes) {
#ifdef __wasi__
    (void)fd; (void)maxbytes; return pv_scopy("", 0);
#else
    if (maxbytes <= 0) maxbytes = 65536;
    if (maxbytes > 16 * 1024 * 1024) maxbytes = 16 * 1024 * 1024;
    char* buf = (char*)malloc((size_t)maxbytes + 1);
    int got = recv((pv_sock_t)fd, buf, (int)maxbytes, 0);
    if (got < 0) got = 0;
    PvStr s = pv_scopy(buf, (int64_t)got);
    free(buf);
    return s;
#endif
}
static int64_t pv_net_write(int64_t fd, PvStr data) {
#ifdef __wasi__
    (void)fd; (void)data; return 0;
#else
    pv_sock_t s = (pv_sock_t)fd;
    int64_t sent = 0;
    while (sent < data.n) {
        int n = send(s, data.p + sent, (int)(data.n - sent), 0);
        if (n <= 0) return sent;
        sent += n;
    }
    return sent;
#endif
}
static void pv_net_close(int64_t fd) {
#ifdef __wasi__
    (void)fd;
#else
#ifdef _WIN32
    closesocket((pv_sock_t)fd);
#else
    close((int)fd);
#endif
#endif
}
#ifndef __wasi__
typedef struct { int64_t id; void* data; } PvThrBox;
static pthread_t pv_thr_handles[512];
static volatile int pv_thr_done[512];
static int pv_thr_state[512];
static pthread_mutex_t pv_thr_lock = PTHREAD_MUTEX_INITIALIZER;
static int64_t pv_thread_start(void* (*fn)(void*), void* data) {
    int slot = -1;
    pthread_mutex_lock(&pv_thr_lock);
    for (int i = 0; i < 512; i++) if (pv_thr_state[i] == 0 || pv_thr_state[i] == 2) { slot = i; break; }
    if (slot >= 0) pv_thr_state[slot] = 1;
    pthread_mutex_unlock(&pv_thr_lock);
    if (slot < 0) return -1;
    PvThrBox* box = (PvThrBox*)malloc(sizeof(PvThrBox));
    box->id = slot;
    box->data = data;
    pv_thr_done[slot] = 0;
    if (pthread_create(&pv_thr_handles[slot], NULL, fn, box) != 0) {
        free(box);
        pthread_mutex_lock(&pv_thr_lock); pv_thr_state[slot] = 0; pthread_mutex_unlock(&pv_thr_lock);
        return -1;
    }
    return slot;
}
static void pv_thread_join(int64_t id) {
    if (id < 0 || id >= 512) return;
    pthread_mutex_lock(&pv_thr_lock);
    if (pv_thr_state[id] != 1) { pthread_mutex_unlock(&pv_thr_lock); return; }
    pv_thr_state[id] = 3;
    pthread_t h = pv_thr_handles[id];
    pthread_mutex_unlock(&pv_thr_lock);
    pthread_join(h, NULL);
    pthread_mutex_lock(&pv_thr_lock); pv_thr_state[id] = 2; pthread_mutex_unlock(&pv_thr_lock);
}
static int64_t pv_thread_done(int64_t id) {
    if (id < 0 || id >= 512) return 1;
    pthread_mutex_lock(&pv_thr_lock);
    int st = pv_thr_state[id];
    pthread_mutex_unlock(&pv_thr_lock);
    if (st == 2) return 1;
    return pv_thr_done[id] ? 1 : 0;
}
#else
static int64_t pv_thread_start(void* (*fn)(void*), void* data) { (void)fn; free(data); pv_bounds_fail("threads are not available on the WASI target"); return -1; }
static void pv_thread_join(int64_t id) { (void)id; }
static int64_t pv_thread_done(int64_t id) { (void)id; return 1; }
#endif
typedef struct PvScopeEnt { int64_t tid; volatile int* done; void* box; struct PvScopeEnt* next; } PvScopeEnt;
typedef struct { volatile int done; int refs; int scoped; } PvTaskBoxBase;
static _Thread_local PvScopeEnt** pv_scope_cur_slot = NULL;
static void pv_scope_register(int64_t tid, volatile int* done, void* boxv) {
    if (!pv_scope_cur_slot) return;
    PvScopeEnt* e = (PvScopeEnt*)malloc(sizeof(PvScopeEnt));
    e->tid = tid; e->done = done; e->box = boxv; e->next = *pv_scope_cur_slot; *pv_scope_cur_slot = e;
    if (boxv) { PvTaskBoxBase* b = (PvTaskBoxBase*)boxv; b->refs++; b->scoped = 1; }
}
typedef struct PvScopeHolder { PvScopeEnt* list; PvScopeEnt** prev; } PvScopeHolder;
static void pv_scope_cleanup(PvScopeHolder** pp) {
    PvScopeHolder* h = *pp;
    if (!h) return;
    PvScopeEnt* e = h->list;
    while (e) {
        PvScopeEnt* nx = e->next;
        pv_thread_join(e->tid);
        if (e->box) { PvTaskBoxBase* b = (PvTaskBoxBase*)e->box; if (b->refs > 0) b->refs--; if (b->refs == 0) free(b); }
        free(e);
        e = nx;
    }
    pv_scope_cur_slot = h->prev;
    free(h);
    *pp = NULL;
}
static PvScopeHolder* pv_scope_enter(void) {
    PvScopeHolder* h = (PvScopeHolder*)malloc(sizeof(PvScopeHolder));
    h->list = NULL; h->prev = pv_scope_cur_slot;
    pv_scope_cur_slot = &h->list;
    return h;
}
static int pv_dbg_breaks[100000];
static int pv_dbg_step = 1;
static char pv_dbg_cmd[256];
static char pv_dbg_watch[16][64];
static char pv_dbg_wval[16][512];
static int pv_dbg_nwatch = 0;
static const char* pv_dbg_frames[256];
static int pv_dbg_depth = 0;
static void pv_dbg_enter(const char* name) {
    if (pv_dbg_depth < 256) pv_dbg_frames[pv_dbg_depth++] = name;
}
static void pv_dbg_leave(void) { if (pv_dbg_depth > 0) pv_dbg_depth--; }
#if defined(__GNUC__) || defined(__clang__)
static void pv_dbg_anchor_cleanup(void* p) { (void)p; pv_dbg_leave(); }
#endif
static int pv_dbg_should_stop(int line) {
    if (pv_dbg_step) return 1;
    return line >= 0 && line < 100000 && pv_dbg_breaks[line];
}
static void pv_dbg_prompt(void) {
    printf("debug> "); fflush(stdout);
    if (!fgets(pv_dbg_cmd, sizeof pv_dbg_cmd, stdin)) { strcpy(pv_dbg_cmd, "q"); return; }
    pv_dbg_cmd[strcspn(pv_dbg_cmd, "\n")] = '\0';
}
static void pv_dbg_backtrace(void) {
    for (int i = pv_dbg_depth - 1; i >= 0; i--)
        printf("  #%d %s\n", pv_dbg_depth - 1 - i, pv_dbg_frames[i]);
    if (pv_dbg_depth == 0) printf("  (no frames)\n");
}
static const char* pv_dbg_str(PvStr s, char* buf, size_t cap) {
    int64_t n = s.n < (int64_t)cap - 1 ? s.n : (int64_t)cap - 1;
    if (n > 0 && s.p) memcpy(buf, s.p, (size_t)n);
    buf[n] = '\0';
    return buf;
}
static void pv_dbg_set_watch(const char* name, const char* val) {
    for (int i = 0; i < pv_dbg_nwatch; i++)
        if (!strcmp(pv_dbg_watch[i], name)) { strcpy(pv_dbg_wval[i], val); printf("watching %s\n", name); return; }
    if (pv_dbg_nwatch >= 16) { printf("too many watchpoints\n"); return; }
    strncpy(pv_dbg_watch[pv_dbg_nwatch], name, 63);
    pv_dbg_watch[pv_dbg_nwatch][63] = '\0';
    strncpy(pv_dbg_wval[pv_dbg_nwatch], val, 511);
    pv_dbg_wval[pv_dbg_nwatch][511] = '\0';
    pv_dbg_nwatch++;
    printf("watching %s\n", name);
}
#ifndef __wasi__
static jmp_buf pv_test_jmp;
static int pv_test_active = 0;
#endif
static void pv_assert_fail(const char* msg) {
#ifndef __wasi__
    pv_error_msg = msg;
    if (pv_jmp_depth > 0) longjmp(pv_jmp_stack[pv_jmp_depth - 1], 1);
    if (pv_test_active) longjmp(pv_test_jmp, 1);
#endif
    fprintf(stderr, "Pyvor assertion failed: %s\n", msg);
    abort();
}
static uint64_t pv_hash_i64(int64_t x) {
    uint64_t z = (uint64_t)x + 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
static uint64_t pv_hash_f64(double x) { uint64_t u; memcpy(&u, &x, sizeof u); return pv_hash_i64((int64_t)u); }
static PvStr pv_str_slice(PvStr s, int64_t lo, int64_t hi, int64_t step, int has_lo, int has_hi) {
    if (step == 0) pv_bounds_fail("slice step cannot be zero");
    int64_t n = s.n, start, stop;
    if (step > 0) {
        start = has_lo ? lo : 0; stop = has_hi ? hi : n;
        if (start < 0) start += n; if (stop < 0) stop += n;
        if (start < 0) start = 0; if (start > n) start = n;
        if (stop < 0) stop = 0; if (stop > n) stop = n;
    } else {
        start = has_lo ? lo : n - 1; stop = has_hi ? hi : -1;
        if (start < 0) start += n; if (has_hi && stop < 0) stop += n;
        if (start >= n) start = n - 1; if (start < -1) start = -1;
        if (stop >= n) stop = n - 1; if (stop < -1) stop = -1;
    }
    PvStr r = pv_str_alloc(n);
    int64_t w = 0;
    if (step > 0) { for (int64_t i = start; i < stop; i += step) r.p[w++] = s.p[i]; }
    else { for (int64_t i = start; i > stop; i += step) { if (i < 0 || i >= n) break; r.p[w++] = s.p[i]; } }
    r.p[w] = '\0'; r.n = w;
    return r;
}
)PYVORHELP";
