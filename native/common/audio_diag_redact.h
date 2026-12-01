/* Allocation-free redaction shared by producers and report export. */
#ifndef SB_AUDIO_REDACT_H
#define SB_AUDIO_REDACT_H
#include <stddef.h>
#include <string.h>
#include <ctype.h>
static int sb_ad_contains_ci(const char *s,const char *needle) {
 size_t n=strlen(needle),i;for(;*s;s++){for(i=0;i<n&&s[i]&&tolower((unsigned char)s[i])==tolower((unsigned char)needle[i]);i++);if(i==n)return 1;}return 0;
}
static void sb_ad_redact_url(const char *input,char *out,size_t capacity) {
 const char *scheme=strstr(input,"://"),*authority,*end,*at=NULL,*p;size_t n=0,i;
 if(!capacity)return;
 out[0]=0;
 if(!scheme||scheme-input>8){const char *v="[unavailable URL]";while(*v&&n+1<capacity)out[n++]=*v++;out[n]=0;return;}
 authority=scheme+3;end=authority;while(*end&&*end!='/'&&*end!='?'&&*end!='#'&&!isspace((unsigned char)*end))end++;
 for(p=authority;p<end;p++)if(*p=='@')at=p;
 for(p=input;p<authority&&n+1<capacity;p++)out[n++]=*p;
 if(at){const char *v="[redacted]@";while(*v&&n+1<capacity)out[n++]=*v++;authority=at+1;}
 p=authority;
 while(*p&&*p!='?'&&*p!='#'&&!isspace((unsigned char)*p)&&*p!='"'&&*p!='\''&&n+1<capacity)out[n++]=*p++;
 if(*p=='?'||*p=='#'){const char *v="?[redacted]";for(i=0;v[i]&&n+1<capacity;i++)out[n++]=v[i];}
 out[n]=0;
 /* Opaque path credentials are conservatively removed too. Preserve origin
  * and short descriptive resource names such as p3-aac-320. */
 {char safe[1024];char *path=strstr(out,"://");size_t used=0;int secret_next=0;
  if(path){path=strchr(path+3,'/');if(path){const char *cursor=out,*end;
   while(cursor<path&&used+1<sizeof safe)safe[used++]=*cursor++;
   while(*cursor&&used+1<sizeof safe){
    if(*cursor=='/'||*cursor=='?'){safe[used++]=*cursor++;if(safe[used-1]=='?'){while(*cursor&&used+1<sizeof safe)safe[used++]=*cursor++;break;}continue;}
    end=cursor;while(*end&&*end!='/'&&*end!='?')end++;
    if(secret_next||(size_t)(end-cursor)>=24||((size_t)(end-cursor)>=16&&!strncmp(cursor,"eyJ",3))){const char *v="[redacted]";while(*v&&used+1<sizeof safe)safe[used++]=*v++;secret_next=0;}
    else{char segment[32];size_t length=(size_t)(end-cursor);memcpy(segment,cursor,length);segment[length]=0;
     secret_next=sb_ad_contains_ci(segment,"token")||sb_ad_contains_ci(segment,"secret")||sb_ad_contains_ci(segment,"password")||!strcmp(segment,"key")||!strcmp(segment,"auth")||!strcmp(segment,"session");
     while(cursor<end&&used+1<sizeof safe)safe[used++]=*cursor++;
    }cursor=end;
   }safe[used]=0;n=used<capacity-1?used:capacity-1;memcpy(out,safe,n);out[n]=0;
  }}
 }
}
static void sb_ad_redact_log(const char *input,char *out,size_t capacity) {
 size_t used=0;const char *p=input;
 while(*p&&used+1<capacity){char line[2048];size_t length=0,i=0;
  while(p[length]&&p[length]!='\n'&&length+1<sizeof line)length++;
  memcpy(line,p,length);line[length]=0;
  if((p[length]&&p[length]!='\n')||sb_ad_contains_ci(line,"%3f")||sb_ad_contains_ci(line,"%253")||sb_ad_contains_ci(line,"authorization")||sb_ad_contains_ci(line,"cookie")||sb_ad_contains_ci(line,"bearer")||sb_ad_contains_ci(line,"password")||sb_ad_contains_ci(line,"token")||sb_ad_contains_ci(line,"secret")||sb_ad_contains_ci(line,"api_key")||sb_ad_contains_ci(line,"apikey")||sb_ad_contains_ci(line,"capability")||sb_ad_contains_ci(line,"pin=")) {
   const char *v="[redacted sensitive log line]";while(*v&&used+1<capacity)out[used++]=*v++;
  }else while(i<length&&used+1<capacity){
   if(!strncmp(line+i,"http://",7)||!strncmp(line+i,"https://",8)){
    char url[1024],clean[1024];size_t k=0;while(i+k<length&&!isspace((unsigned char)line[i+k])&&k+1<sizeof url)k++;
    memcpy(url,line+i,k);url[k]=0;sb_ad_redact_url(url,clean,sizeof clean);
    {const char *v=clean;while(*v&&used+1<capacity)out[used++]=*v++;}i+=k;while(i<length&&!isspace((unsigned char)line[i]))i++;
   }else out[used++]=line[i++];
  }
  p+=length;
  /* Oversized lines are discarded as one unit: never leak a credential suffix. */
  while(*p&&*p!='\n')p++;
  if(*p=='\n'){if(used+1<capacity)out[used++]='\n';p++;}
 }
 out[used]=0;
}
#endif
