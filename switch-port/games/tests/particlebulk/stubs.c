/* What the driven psdisp.c functions call outside the unit (tests/particlebulk/run.sh), without the game's headers.
 * Everything else psdisp.c names is left unresolved at the link (never called here: a call would crash the test). */

double __frsqrte(double x) { return 1.0 / __builtin_sqrt(x); }
double __fabs(double x) { return __builtin_fabs(x); /* (not fabs: the game unit defines fabs as a call of this) */ }
int lbl_80478AC8[1] = {0x00800000}; /* FLT_MIN */
int lbl_80478AC0[1] = {0x7FC00000}; /* NAN */
void colo_fx_scope(int on) { (void) on; }
