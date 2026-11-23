/* No listener, login or credential handling. Fixed unprivileged WP1 shell only. */
#ifndef SB_TERMINAL_HOST_POC
#error "This fixture must never be compiled into a production service"
#endif
#include "protocol.h"
#include "lifecycle.h"
#include <pty.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <signal.h>
#include <poll.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>

static volatile sig_atomic_t stopping;
static void stop(int sig){(void)sig;stopping=1;}
static uint64_t now_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;}
static void group_signal(pid_t pg,int sig){if(pg>1&&pg!=getpgrp())kill(-pg,sig);}

int sb_supervisor_run(int fd) {
    if(!wp1_unprivileged())return 77;
    /* Host fixture must not acquire privilege through setuid/file capabilities. */
    if(prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))return 77;
    int kind=0; socklen_t kn=sizeof kind;struct sockaddr_storage addr;socklen_t an=sizeof addr;
    if(getsockopt(fd,SOL_SOCKET,SO_TYPE,&kind,&kn)||kind!=SOCK_SEQPACKET||
       getsockname(fd,(struct sockaddr*)&addr,&an)||addr.ss_family!=AF_UNIX)return 78;
    if(!wp1_close_fds(fd))return 79;
    struct rlimit core={0,0};if(setrlimit(RLIMIT_CORE,&core))return 79;
    signal(SIGTERM,stop);signal(SIGINT,stop);signal(SIGHUP,stop);signal(SIGPIPE,SIG_IGN);
    pid_t owner=getppid();
    if(prctl(PR_SET_PDEATHSIG,SIGTERM)||getppid()!=owner)return 80;
#ifdef PR_SET_CHILD_SUBREAPER
    /* Host enhancement only; absence on a legacy kernel is not fatal. */
    (void)prctl(PR_SET_CHILD_SUBREAPER,1);
#endif
    /* The harness reserves/authenticates the slot before sending START. */
    unsigned char first[16];unsigned ft;size_t fl;
    struct pollfd startfd={fd,POLLIN,0};
    if(poll(&startfd,1,5000)!=1)return 81;
    ssize_t firstn=wp1_recv(fd,first,sizeof first);
    if(firstn<=0||!wp1_parse(first,(size_t)firstn,&ft,&fl)||ft!=WP1_START||fl)return 81;
    int master=-1,slave=-1;struct winsize ws={24,80,0,0};
    if(openpty(&master,&slave,NULL,NULL,&ws)||!wp1_nonblock(fd)||!wp1_nonblock(master))return 81;
    /* PTY kernel defaults supply canonical input, echo, ISIG and OPOST. */
    pid_t child=fork();
    if(child<0){close(master);close(slave);return 82;}
    if(!child){
        close(master);close(fd);
        signal(SIGTERM,SIG_DFL);signal(SIGINT,SIG_DFL);signal(SIGHUP,SIG_DFL);signal(SIGPIPE,SIG_DFL);
        if(setsid()<0||ioctl(slave,TIOCSCTTY,0)<0)_exit(83);
        for(int i=0;i<3;i++)if(dup2(slave,i)<0)_exit(84);
        if(slave>2)close(slave);
        if(!wp1_close_fds(-1))_exit(84);
        char *args[]={"/bin/sh","-i",NULL};
        char *env[]={"PATH=/usr/bin:/bin","TERM=xterm","LANG=C.UTF-8","HOME=.","PS1=wp1$ ",NULL};
        execve(args[0],args,env);_exit(85);
    }
    close(slave);
    unsigned char input[WP1_QUEUE],pending[WP1_DATA+8],packet[WP1_DATA+8],info[8];
    size_t inlen=0,outlen=0;pid_t lastgroup=0;int result=0;
    wp1_u32(info,(uint32_t)child);outlen=wp1_packet(pending,WP1_READY,info,4);
    while(!stopping){
        int status;pid_t reaped=waitpid(child,&status,WNOHANG);
        if(reaped==child){result=0;break;}
        if(reaped<0){result=86;break;}
        pid_t fg=tcgetpgrp(master);
        if(!outlen&&fg>0&&fg!=lastgroup){
            wp1_u32(info,(uint32_t)fg);outlen=wp1_packet(pending,WP1_GROUP,info,4);lastgroup=fg;
        }
        struct pollfd f[2]={{fd,(short)((inlen<=WP1_QUEUE-WP1_DATA?POLLIN:0)|(outlen?POLLOUT:0)),0},
                           {master,(short)((!outlen?POLLIN:0)|(inlen?POLLOUT:0)),0}};
        int n=poll(f,2,20);if(n<0){if(errno==EINTR)continue;result=87;break;}
        if(f[0].revents&(POLLHUP|POLLERR|POLLNVAL))break;
        if(f[0].revents&POLLOUT){
            ssize_t sent=send(fd,pending,outlen,MSG_DONTWAIT|MSG_NOSIGNAL);
            if(sent==(ssize_t)outlen)outlen=0;
            else if(sent>=0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)){result=88;break;}
        }
        if(f[0].revents&POLLIN){
            ssize_t got=wp1_recv(fd,packet,sizeof packet);unsigned type;size_t length;
            if(!got)break;
            if(got<0){if(got==-2||(errno!=EAGAIN&&errno!=EINTR)){result=89;break;}}
            else if(!wp1_parse(packet,(size_t)got,&type,&length)){result=90;break;}
            else if(type==WP1_INPUT&&length&&length<=WP1_QUEUE-inlen){memcpy(input+inlen,packet+8,length);inlen+=length;}
            else if(type==WP1_RESIZE&&length==4){
                ws.ws_row=(unsigned short)(((unsigned)packet[8]<<8)|packet[9]);
                ws.ws_col=(unsigned short)(((unsigned)packet[10]<<8)|packet[11]);
                if(ws.ws_row<2||ws.ws_col<2||ws.ws_row>300||ws.ws_col>500||ioctl(master,TIOCSWINSZ,&ws)){result=91;break;}
            }else if(type==WP1_CLOSE&&!length)break;
            else {result=92;break;}
        }
        if(inlen&&(f[1].revents&POLLOUT)){
            ssize_t wrote=write(master,input,inlen);
            if(wrote>0){memmove(input,input+wrote,inlen-(size_t)wrote);inlen-=(size_t)wrote;}
            else if(wrote<0&&errno!=EAGAIN&&errno!=EINTR){result=93;break;}
        }
        if(!outlen&&(f[1].revents&(POLLIN|POLLHUP))){
            unsigned char data[WP1_DATA];ssize_t got=read(master,data,sizeof data);
            if(got>0)outlen=wp1_packet(pending,WP1_OUTPUT,data,(size_t)got);
            else if(!got||(got<0&&errno==EIO))break;
            else if(errno!=EAGAIN&&errno!=EINTR){result=94;break;}
        }
    }
    /* Own only these terminal process groups; never kill arbitrary PIDs. */
    pid_t fg=tcgetpgrp(master);group_signal(fg,SIGHUP);group_signal(child,SIGHUP);
    wp1_signal_session(child,SIGTERM);
    group_signal(fg,SIGTERM);group_signal(child,SIGTERM);close(master);close(fd);
    uint64_t deadline=now_ms()+250;int status;
    while(now_ms()<deadline){while(waitpid(-1,&status,WNOHANG)>0){}poll(NULL,0,10);}
    group_signal(fg,SIGKILL);group_signal(child,SIGKILL);
    wp1_signal_session(child,SIGKILL);
    deadline=now_ms()+1000;
    while(now_ms()<deadline){pid_t p=waitpid(-1,&status,WNOHANG);if(p<0&&errno==ECHILD)break;if(!p)poll(NULL,0,10);}
    memset(input,0,sizeof input);return result;
}
int main(int argc,char **argv){
#ifdef SB_TERMINAL_POC_LINK_CHECK
    (void)argc;(void)argv;return 77; /* ARM link checks are deliberately non-operational. */
#else
    if(argc!=3||strcmp(argv[1],"--ipc-fd")||strcmp(argv[2],"3"))return 64;
    return sb_supervisor_run(3);
#endif
}
