/*
 * pkrt.c - (the packs' copy of live/common/lvrt.c) the 64-bit division helpers a 32-bit build needs (the compiler calls these for
 * LONGLONG / and %). The kernel has its own; a program has to bring them along.
 */
#ifdef __i386__
typedef unsigned long long u64;
typedef long long s64;

u64 __udivmoddi4(u64 num, u64 den, u64 *rem)
{
    u64 q = 0, r = 0;
    if (den == 0) { if (rem) *rem = 0; return 0; }
    if ((den >> 32) == 0 && (num >> 32) == 0) {
        unsigned n = (unsigned)num, d = (unsigned)den;
        if (rem) *rem = n % d;
        return n / d;
    }
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((num >> i) & 1);
        if (r >= den) { r -= den; q |= 1ULL << i; }
    }
    if (rem) *rem = r;
    return q;
}
u64 __udivdi3(u64 a, u64 b) { return __udivmoddi4(a, b, 0); }
u64 __umoddi3(u64 a, u64 b) { u64 r; __udivmoddi4(a, b, &r); return r; }
s64 __divdi3(s64 a, s64 b)
{
    int neg = (a < 0) ^ (b < 0);
    u64 q = __udivmoddi4(a < 0 ? -(u64)a : (u64)a, b < 0 ? -(u64)b : (u64)b, 0);
    return neg ? -(s64)q : (s64)q;
}
s64 __moddi3(s64 a, s64 b)
{
    u64 r;
    __udivmoddi4(a < 0 ? -(u64)a : (u64)a, b < 0 ? -(u64)b : (u64)b, &r);
    return a < 0 ? -(s64)r : (s64)r;
}
s64 __divmoddi4(s64 a, s64 b, s64 *rem)
{
    s64 q = __divdi3(a, b);
    if (rem) *rem = a - q * b;
    return q;
}
#else
typedef int pkrt_empty;
#endif
