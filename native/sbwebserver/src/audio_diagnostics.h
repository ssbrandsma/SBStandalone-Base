#ifndef SB_AUDIO_DIAGNOSTICS_H
#define SB_AUDIO_DIAGNOSTICS_H
#include "mongoose.h"
void audio_diagnostics_init(void);
void audio_diagnostics_free(void);
int audio_diagnostics_handle(struct mg_connection *, struct mg_http_message *);
#endif
