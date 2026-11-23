#ifndef SB_WEB_TERMINAL_H
#define SB_WEB_TERMINAL_H
#include "mongoose.h"
void terminal_init(const char *web_root);
int terminal_event(struct mg_connection *, int, void *);
void terminal_tick(void);
int terminal_active(void);
void terminal_shutdown(void);
#endif
