#define _POSIX_C_SOURCE 200809L
#include "crash_archive.h"
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Root's crash reports are small NAND-backed files, never core dumps. Copy
 * in bounded buffers and remove a source only after durable byte verification.
 * The archive is private, outside the firmware's nonrecursive /root scan.
 */
int sb_crash_archive_name(const char *name)
{
    size_t n=name?strlen(name):0;
    if(n<10||n>180||strncmp(name,"crashlog.",9)||strstr(name,".."))return 0;
    for(size_t i=9;i<n;i++)
        if(!isalnum((unsigned char)name[i])&&name[i]!='_'&&name[i]!='-'&&name[i]!='.')return 0;
    return 1;
}

static int private_directory(const char *path,int create)
{
    char copy[512];struct stat st;
    if(!path||path[0]!='/'||strlen(path)>=sizeof copy){errno=EINVAL;return -1;}
    strcpy(copy,path);int fd=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(fd<0)return -1;
    char *save=NULL,*part=strtok_r(copy,"/",&save);
    if(!part){close(fd);errno=EINVAL;return -1;}
    while(part){
        if(!strcmp(part,".")||!strcmp(part,"..")){close(fd);errno=EINVAL;return -1;}
        int next=openat(fd,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(next<0&&errno==ENOENT&&create){
            if(!mkdirat(fd,part,0700)){
                if(fsync(fd)){close(fd);return -1;}
            }else if(errno!=EEXIST){close(fd);return -1;}
            next=openat(fd,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        }
        close(fd);if(next<0)return -1;fd=next;part=strtok_r(NULL,"/",&save);
    }
    if(fstat(fd,&st)||st.st_uid!=geteuid()||!S_ISDIR(st.st_mode))goto fail;
    if((st.st_mode&0777)!=0700){if(!create||fchmod(fd,0700))goto fail;}
    return fd;
fail:close(fd);errno=EPERM;return -1;
}

int sb_crash_archive_open(int create)
{
    const char *override=getenv("SB_CRASH_ARCHIVE_DIR");
    if(override&&*override)return private_directory(override,create);
    FILE *mounts=fopen("/proc/mounts","r");
    char device[256],path[256],kind[64],rest[512];int extended=0;
    while(mounts&&fscanf(mounts,"%255s %255s %63s %511[^\n]\n",device,path,kind,rest)==4)
        if(!strcmp(path,"/mnt/sbdata")&&(!strcmp(device,"ubi0:sbdata")||!strcmp(device,"/dev/ubi0_5"))&&
           (!strcmp(kind,"ubifs")||!strcmp(kind,"sbubifs")))extended=1;
    if(mounts)fclose(mounts);
    return private_directory(extended?"/mnt/sbdata/crashlogs":"/etc/standalonebase-crashlogs",create);
}

static int same_source(const struct stat *a,const struct stat *b)
{
    return a->st_dev==b->st_dev&&a->st_ino==b->st_ino&&a->st_size==b->st_size&&
        a->st_mtim.tv_sec==b->st_mtim.tv_sec&&a->st_mtim.tv_nsec==b->st_mtim.tv_nsec;
}

static int copy_report(int source,int archive,const char *name,unsigned sequence)
{
    int input=-1,output=-1,ok=0;struct stat before,after,current;
    char temporary[96],destination[256];unsigned char a[16384],b[16384];
    time_t now=time(NULL);
    input=openat(source,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(input<0)return 0;
    if(fstat(input,&before)||!S_ISREG(before.st_mode)||before.st_uid!=geteuid()||before.st_nlink!=1){close(input);return 0;}
    if(before.st_size<0||before.st_size>64*1024*1024){close(input);errno=EFBIG;return -1;}
    snprintf(temporary,sizeof temporary,".pending-%lld-%ld-%u",(long long)now,(long)getpid(),sequence);
    snprintf(destination,sizeof destination,"%s.%lld-%ld-%u.txt",name,(long long)now,(long)getpid(),sequence);
    if(!sb_crash_archive_name(destination)){close(input);errno=EINVAL;return -1;}
    if(!fstatat(archive,destination,&current,AT_SYMLINK_NOFOLLOW)||errno!=ENOENT){close(input);return -1;}
    output=openat(archive,temporary,O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(output<0){close(input);return -1;}
    for(;;){
        ssize_t n=read(input,a,sizeof a);if(n<0&&errno==EINTR)continue;if(n<0)goto done;if(!n)break;
        ssize_t offset=0;
        while(offset<n){ssize_t w=write(output,a+offset,(size_t)(n-offset));if(w<0&&errno==EINTR)continue;if(w<=0)goto done;offset+=w;}
    }
    if(fsync(output)||fstat(input,&after)||!same_source(&before,&after)||
       lseek(input,0,SEEK_SET)<0||lseek(output,0,SEEK_SET)<0)goto done;
    for(off_t offset=0;offset<before.st_size;){
        size_t count=(size_t)(before.st_size-offset);if(count>sizeof a)count=sizeof a;
        ssize_t n=pread(input,a,count,offset),m=pread(output,b,count,offset);
        if(n!=(ssize_t)count||m!=n||memcmp(a,b,count))goto done;
        offset+=n;
    }
    if(fstat(input,&after)||!same_source(&before,&after)||
       fstatat(source,name,&current,AT_SYMLINK_NOFOLLOW)||!same_source(&before,&current))goto done;
    struct timespec times[2]={before.st_atim,before.st_mtim};
    if(futimens(output,times)||fsync(output))goto done;
    if(renameat(archive,temporary,archive,destination)||fsync(archive))goto done;
    /* Failure to unlink leaves a complete archive and the original report. */
    if(unlinkat(source,name,0)||fsync(source))goto done;
    ok=1;
done:
    close(input);close(output);
    if(!ok)unlinkat(archive,temporary,0);
    return ok?1:-1;
}

int sb_crash_archive_run(void)
{
    const char *source_path=getenv("SB_CRASH_SOURCE_DIR");
    if(!source_path||!*source_path)source_path="/root";
    int source=open(source_path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(source<0){perror("crash archive source");return 1;}
    DIR *entries=fdopendir(source);if(!entries){close(source);return 1;}
    int archive=-1,archived=0,failed=0,skipped=0;unsigned sequence=0;struct dirent *entry;
    while((entry=readdir(entries))){
        if(!sb_crash_archive_name(entry->d_name))continue;
        if(archive<0){
            archive=sb_crash_archive_open(1);
            if(archive<0){perror("crash archive destination");failed++;break;}
            struct stat a,b;
            if(fstat(source,&a)||fstat(archive,&b)||(a.st_dev==b.st_dev&&a.st_ino==b.st_ino)){
                fputs("crash archive source and destination must differ\n",stderr);failed++;break;
            }
        }
        int result=copy_report(source,archive,entry->d_name,++sequence);
        if(result>0)archived++;else if(result<0)failed++;else skipped++;
    }
    if(archive>=0)close(archive);
    closedir(entries);
    printf("{\"archived\":%d,\"failed\":%d,\"skipped\":%d}\n",archived,failed,skipped);
    return failed?1:0;
}
