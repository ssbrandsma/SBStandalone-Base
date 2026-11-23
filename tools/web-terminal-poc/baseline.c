/* Non-operational Mongoose HTTP size baseline; no shell/terminal capability. */
#include "mongoose.h"
static void event(struct mg_connection *c,int ev,void *data){
    (void)data;if(ev==MG_EV_HTTP_MSG)mg_http_reply(c,200,"","{}");
}
int sb_baseline(void){struct mg_mgr mgr;mg_mgr_init(&mgr);
    if(!mg_http_listen(&mgr,"http://127.0.0.1:0",event,NULL))return 1;
    mg_mgr_poll(&mgr,5);mg_mgr_free(&mgr);return 0;}
int main(void){return 77;}
