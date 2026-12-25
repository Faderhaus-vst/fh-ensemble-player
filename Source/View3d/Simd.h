#pragma once

// Vier Werte auf einmal: SSE2 auf Intel und AMD, sonst (Apple-Chip) einfaches C++, das der Compiler selbst zusammenfasst.
// FH_NO_SSE erzwingt den zweiten Weg zum Prüfen: die Bilder müssen gleich sein.

#include <cstdint>
#include <cstring>

#if ! defined (FH_NO_SSE) && (defined (_M_X64) || defined (__SSE2__))
 #define FH_SSE 1
 #include <emmintrin.h>
#endif

namespace ens::v3::simd
{
   #if FH_SSE
    using Ints = __m128i;
    using Floats = __m128;

    inline Ints all (uint32_t x)                            { return _mm_set1_epi32 ((int) x); }
    inline Floats all (float x)                             { return _mm_set1_ps (x); }
    inline Floats floats (float a, float b, float c, float d) { return _mm_setr_ps (a, b, c, d); }
    inline Floats add (Floats a, Floats b)                  { return _mm_add_ps (a, b); }
    inline Floats load (const float* p)                     { return _mm_loadu_ps (p); }
    inline Ints load (const uint32_t* p)                    { return _mm_loadu_si128 (reinterpret_cast<const __m128i*> (p)); }
    inline void store (float* p, Floats a)                  { _mm_storeu_ps (p, a); }
    inline void store (uint32_t* p, Ints a)                 { _mm_storeu_si128 (reinterpret_cast<__m128i*> (p), a); }
    /** Maske: alle Bits gesetzt, wo a größer ist. */
    inline Ints greater (Floats a, Floats b)                { return _mm_castps_si128 (_mm_cmpgt_ps (a, b)); }
    inline bool any (Ints mask)                             { return _mm_movemask_epi8 (mask) != 0; }
    /** a, wo die Maske gesetzt ist, sonst b. */
    inline Ints choose (Ints mask, Ints a, Ints b)          { return _mm_or_si128 (_mm_and_si128 (mask, a), _mm_andnot_si128 (mask, b)); }
    inline Floats choose (Ints mask, Floats a, Floats b)    { return _mm_castsi128_ps (choose (mask, _mm_castps_si128 (a), _mm_castps_si128 (b))); }
    /** Mittelwert je Byte, aufgerundet. */
    inline Ints averageBytes (Ints a, Ints b)               { return _mm_avg_epu8 (a, b); }
    /** a0 a2 b0 b2 und a1 a3 b1 b3. */
    inline Ints even (Ints a, Ints b)                       { return _mm_castps_si128 (_mm_shuffle_ps (_mm_castsi128_ps (a), _mm_castsi128_ps (b), _MM_SHUFFLE (2, 0, 2, 0))); }
    inline Ints odd (Ints a, Ints b)                        { return _mm_castps_si128 (_mm_shuffle_ps (_mm_castsi128_ps (a), _mm_castsi128_ps (b), _MM_SHUFFLE (3, 1, 3, 1))); }
   #else
    struct Ints { uint32_t v[4]; };
    struct Floats { float v[4]; };

    template <typename F> inline Ints eachInt (F f)         { Ints r; for (int i = 0; i < 4; ++i) r.v[i] = f (i); return r; }
    template <typename F> inline Floats eachFloat (F f)     { Floats r; for (int i = 0; i < 4; ++i) r.v[i] = f (i); return r; }

    inline Ints all (uint32_t x)                            { return eachInt ([&] (int) { return x; }); }
    inline Floats all (float x)                             { return eachFloat ([&] (int) { return x; }); }
    inline Floats floats (float a, float b, float c, float d) { return { { a, b, c, d } }; }
    inline Floats add (Floats a, Floats b)                  { return eachFloat ([&] (int i) { return a.v[i] + b.v[i]; }); }
    inline Floats load (const float* p)                     { return eachFloat ([&] (int i) { return p[i]; }); }
    inline Ints load (const uint32_t* p)                    { return eachInt ([&] (int i) { return p[i]; }); }
    inline void store (float* p, Floats a)                  { std::memcpy (p, a.v, sizeof (a.v)); }
    inline void store (uint32_t* p, Ints a)                 { std::memcpy (p, a.v, sizeof (a.v)); }
    inline Ints greater (Floats a, Floats b)                { return eachInt ([&] (int i) { return a.v[i] > b.v[i] ? 0xffffffffu : 0u; }); }
    inline bool any (Ints mask)                             { return (mask.v[0] | mask.v[1] | mask.v[2] | mask.v[3]) != 0; }
    inline Ints choose (Ints mask, Ints a, Ints b)          { return eachInt ([&] (int i) { return mask.v[i] != 0 ? a.v[i] : b.v[i]; }); }
    inline Floats choose (Ints mask, Floats a, Floats b)    { return eachFloat ([&] (int i) { return mask.v[i] != 0 ? a.v[i] : b.v[i]; }); }
    inline Ints averageBytes (Ints a, Ints b)               { return eachInt ([&] (int i) { return (a.v[i] | b.v[i]) - (((a.v[i] ^ b.v[i]) & 0xfefefefeu) >> 1); }); }
    inline Ints even (Ints a, Ints b)                       { return { { a.v[0], a.v[2], b.v[0], b.v[2] } }; }
    inline Ints odd (Ints a, Ints b)                        { return { { a.v[1], a.v[3], b.v[1], b.v[3] } }; }
   #endif
}
