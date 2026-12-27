/* A game NRO has no launcher of its own: started directly, it goes straight into the game, with what the Orre Launcher's last
 * Play left in launcher.env (port patch 39 reads it, then settings.txt). These are the functions the game's patches call in the
 * launcher; there is no online here. */
#include <stddef.h>
#include "horizon.h"

int colo_switch_session = 1;
int colo_switch_launcher(void) { return 1; }
int colo_switch_session_key(const char* line) { (void)line; return 0; }
void colo_switch_online_join(void) {}
void colo_switch_net_thread(const char* name) { (void)name; }
int colo_switch_coop_linked(void) { return 0; }
int colo_switch_coop_send(const char* text) { (void)text; return 0; }
int colo_switch_coop_poll(char* line, size_t line_size, char* data, size_t data_size)
{
    (void)line; (void)line_size; (void)data; (void)data_size;
    return 0;
}
