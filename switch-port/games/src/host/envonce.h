/* COLO_ENV_ONCE(name): getenv(name) for a test aid asked at every pad read or retrace (host/test.c's pad read wrapper and
 * the test aids it calls), read once per call place on the Switch: newlib's getenv walks the whole environment
 * (settings.txt's lines and launcher.env's) with strncmp each time, ~25 times a pad read (the console's Phenac battle
 * profile, md5 56027084: getenv's _findenv_r and strncmp ~1 % of the game thread). Only for names nothing sets after the
 * game has started (main.c and horizon.c set the environment before; netcoop.c's set_rule changes only the rules'
 * COLO_DIFFICULTY ... COLO_SKIP_MOVE_PROMPT, never one of these). Game thread only. Elsewhere: getenv, as before. */
#ifndef COLO_ENVONCE_H
#define COLO_ENVONCE_H
#include <stdlib.h>
#ifdef __SWITCH__
#define COLO_ENV_ONCE(name) __extension__ ({ static const char* colo_env_v_; static int colo_env_got_; \
    if (!colo_env_got_) { colo_env_v_ = getenv(name); colo_env_got_ = 1; } colo_env_v_; })
#else
#define COLO_ENV_ONCE(name) getenv(name)
#endif
#endif
