/* Small 3D vector helpers on double[3] (the Pokédex's models in dexhsd.c, Customize's motions in heroretarget.c). Header-only. */
#pragma once
#include <math.h>
#include <string.h>

typedef double V3[3];

static inline void v_sub(const double* a, const double* b, double* o) { o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2]; }
static inline void v_add(const double* a, const double* b, double* o) { o[0] = a[0] + b[0]; o[1] = a[1] + b[1]; o[2] = a[2] + b[2]; }
static inline void v_scale(const double* a, double k, double* o) { o[0] = a[0] * k; o[1] = a[1] * k; o[2] = a[2] * k; }
static inline double v_dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline void v_cross(const double* a, const double* b, double* o) { V3 r = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] }; memcpy(o, r, sizeof r); }
/* a/|a|, with a hair added so a zero vector stays zero instead of dividing by 0 */
static inline void v_unit(const double* a, double* o) { v_scale(a, sqrt(1 / (1e-10 + v_dot(a, a))), o); }
