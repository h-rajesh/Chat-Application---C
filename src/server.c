/*
 * C Real-Time Multi-Client Chat Server
 * WebSocket RFC 6455 handshake + text frames, threaded client handling.
 * Windows: gcc -std=c11 -O2 src/server.c -o chat_server.exe -lws2_32
 * Linux:   gcc -std=c11 -O2 -pthread src/server.c -o chat_server
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <ctype.h>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  typedef SOCKET socket_t;
  typedef HANDLE thread_t;
  typedef CRITICAL_SECTION mutex_t;
  #define CLOSESOCK closesocket
  #define SOCK_INVALID INVALID_SOCKET
  #define THREAD_RETURN DWORD WINAPI
  #define THREAD_ARG LPVOID
  #define THREAD_EXIT return 0
  static void mutex_init(mutex_t *m) { InitializeCriticalSection(m); }
  static void mutex_lock(mutex_t *m) { EnterCriticalSection(m); }
  static void mutex_unlock(mutex_t *m) { LeaveCriticalSection(m); }
#else
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  #include <pthread.h>
  typedef int socket_t;
  typedef pthread_t thread_t;
  typedef pthread_mutex_t mutex_t;
  #define CLOSESOCK close
  #define SOCK_INVALID (-1)
  #define THREAD_RETURN void *
  #define THREAD_ARG void *
  #define THREAD_EXIT return NULL
  static void mutex_init(mutex_t *m) { pthread_mutex_init(m, NULL); }
  static void mutex_lock(mutex_t *m) { pthread_mutex_lock(m); }
  static void mutex_unlock(mutex_t *m) { pthread_mutex_unlock(m); }
#endif

#define DEFAULT_PORT 8080
#define MAX_CLIENTS 100
#define MAX_NAME 25
#define MAX_MESSAGE 1000
#define HISTORY_LIMIT 80
#define REQUEST_SIZE 8192

typedef struct {
    socket_t socket;
    int active;
    char name[MAX_NAME + 1];
} Client;

static Client clients[MAX_CLIENTS];
static char history[HISTORY_LIMIT][2600];
static int history_count = 0;
static mutex_t clients_mutex;
static mutex_t history_mutex;

static int send_all(socket_t s, const unsigned char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int n = (int)send(s, (const char *)buf + sent, (int)(len - sent), 0);
        if (n <= 0) return 0;
        sent += (size_t)n;
    }
    return 1;
}

static void json_escape(const char *src, char *dst, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 2 < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') { dst[j++] = '\\'; dst[j++] = (char)c; }
        else if (c == '\n') { dst[j++] = '\\'; dst[j++] = 'n'; }
        else if (c == '\r') { dst[j++] = '\\'; dst[j++] = 'r'; }
        else if (c >= 32) dst[j++] = (char)c;
    }
    dst[j] = '\0';
}

static void url_decode(const char *src, char *dst, size_t cap) {
    size_t j = 0;
    while (*src && j + 1 < cap) {
        if (*src == '+') { dst[j++] = ' '; src++; }
        else if (*src == '%' && isxdigit((unsigned char)src[1]) && isxdigit((unsigned char)src[2])) {
            char h[3] = {src[1], src[2], 0};
            dst[j++] = (char)strtol(h, NULL, 16);
            src += 3;
        } else dst[j++] = *src++;
    }
    dst[j] = '\0';
}

static void clean_name(char *name) {
    size_t n = strlen(name);
    while (n && isspace((unsigned char)name[n-1])) name[--n] = '\0';
    size_t start = 0;
    while (name[start] && isspace((unsigned char)name[start])) start++;
    if (start) memmove(name, name + start, strlen(name + start) + 1);
    for (size_t i = 0; name[i]; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!(isalnum(c) || c == ' ' || c == '_' || c == '-' || c >= 128)) name[i] = '_';
    }
}

static int sha1_base64(const unsigned char *input, size_t len, char *out, size_t outcap) {
    /* Compact SHA-1 implementation for the WebSocket accept key. */
    uint32_t h0=0x67452301, h1=0xEFCDAB89, h2=0x98BADCFE, h3=0x10325476, h4=0xC3D2E1F0;
    size_t padded = ((len + 9 + 63) / 64) * 64;
    unsigned char *msg = (unsigned char *)calloc(padded, 1);
    if (!msg) return 0;
    memcpy(msg, input, len); msg[len] = 0x80;
    uint64_t bits = (uint64_t)len * 8;
    for (int i=0;i<8;i++) msg[padded-1-i]=(unsigned char)(bits>>(i*8));
    for (size_t off=0; off<padded; off+=64) {
        uint32_t w[80];
        for (int i=0;i<16;i++) w[i]=((uint32_t)msg[off+i*4]<<24)|((uint32_t)msg[off+i*4+1]<<16)|((uint32_t)msg[off+i*4+2]<<8)|msg[off+i*4+3];
        for (int i=16;i<80;i++) { uint32_t x=w[i-3]^w[i-8]^w[i-14]^w[i-16]; w[i]=(x<<1)|(x>>31); }
        uint32_t a=h0,b=h1,c=h2,d=h3,e=h4;
        for (int i=0;i<80;i++) {
            uint32_t f,k;
            if(i<20){f=(b&c)|((~b)&d);k=0x5A827999;}
            else if(i<40){f=b^c^d;k=0x6ED9EBA1;}
            else if(i<60){f=(b&c)|(b&d)|(c&d);k=0x8F1BBCDC;}
            else{f=b^c^d;k=0xCA62C1D6;}
            uint32_t rot=(a<<5)|(a>>27), temp=rot+f+e+k+w[i];
            e=d;d=c;c=(b<<30)|(b>>2);b=a;a=temp;
        }
        h0+=a;h1+=b;h2+=c;h3+=d;h4+=e;
    }
    free(msg);
    unsigned char digest[20];
    uint32_t hs[5]={h0,h1,h2,h3,h4};
    for(int i=0;i<5;i++)for(int j=0;j<4;j++)digest[i*4+j]=(unsigned char)(hs[i]>>(24-j*8));
    const char *tbl="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t j=0;
    for(int i=0;i<20;i+=3){
        unsigned int a=digest[i], b=(i+1<20)?digest[i+1]:0, c=(i+2<20)?digest[i+2]:0;
        if(j+4>=outcap)return 0;
        out[j++]=tbl[a>>2]; out[j++]=tbl[((a&3)<<4)|(b>>4)];
        out[j++]=(i+1<20)?tbl[((b&15)<<2)|(c>>6)]:'=';
        out[j++]=(i+2<20)?tbl[c&63]:'=';
    }
    out[j]='\0';
    return 1;
}

static int ws_send_text(socket_t s, const char *message) {
    size_t len = strlen(message);
    unsigned char header[10]; size_t hlen=0;
    header[0]=0x81;
    if(len<126){header[1]=(unsigned char)len;hlen=2;}
    else if(len<=65535){header[1]=126;header[2]=(unsigned char)(len>>8);header[3]=(unsigned char)len;hlen=4;}
    else {return 0;} /* Messages are intentionally capped below 64 KB. */
    return send_all(s,header,hlen) && send_all(s,(const unsigned char *)message,len);
}

static void broadcast(const char *message) {
    mutex_lock(&clients_mutex);
    for(int i=0;i<MAX_CLIENTS;i++){
        if(clients[i].active && !ws_send_text(clients[i].socket,message)){
            /* The owning client thread performs cleanup after its next receive. */
        }
    }
    mutex_unlock(&clients_mutex);
}

static int active_count(void) {
    int n=0; mutex_lock(&clients_mutex);
    for(int i=0;i<MAX_CLIENTS;i++) if(clients[i].active)n++;
    mutex_unlock(&clients_mutex); return n;
}

static void send_presence(void) {
    char msg[128]; snprintf(msg,sizeof(msg),"{\"type\":\"presence\",\"online\":%d}",active_count());
    broadcast(msg);
}

static void history_add(const char *json) {
    mutex_lock(&history_mutex);
    if(history_count < HISTORY_LIMIT) snprintf(history[history_count++],sizeof(history[0]),"%s",json);
    else { memmove(history,history+1,(HISTORY_LIMIT-1)*sizeof(history[0])); snprintf(history[HISTORY_LIMIT-1],sizeof(history[0]),"%s",json); }
    mutex_unlock(&history_mutex);
}

static void send_history(socket_t s) {
    mutex_lock(&history_mutex);
    for(int i=0;i<history_count;i++) ws_send_text(s,history[i]);
    mutex_unlock(&history_mutex);
}

static int read_exact(socket_t s, unsigned char *buf, size_t len) {
    size_t got=0;
    while(got<len){int n=(int)recv(s,(char *)buf+got,(int)(len-got),0);if(n<=0)return 0;got+=(size_t)n;}
    return 1;
}

/* Reads one masked client text frame. Returns 1=text, 0=closed/error, -1=ignored control/binary. */
static int ws_read_frame(socket_t s, char *out, size_t cap) {
    unsigned char h[2];
    if(!read_exact(s,h,2))return 0;
    int opcode=h[0]&0x0F, masked=(h[1]&0x80)!=0;
    uint64_t len=h[1]&0x7F;
    if(len==126){unsigned char x[2];if(!read_exact(s,x,2))return 0;len=((uint64_t)x[0]<<8)|x[1];}
    else if(len==127){unsigned char x[8];if(!read_exact(s,x,8))return 0;len=0;for(int i=0;i<8;i++)len=(len<<8)|x[i];}
    if(len>MAX_MESSAGE || len+1>cap)return 0;
    unsigned char mask[4]={0};
    if(masked && !read_exact(s,mask,4))return 0;
    unsigned char *payload=(unsigned char *)malloc((size_t)len+1);
    if(!payload)return 0;
    if(!read_exact(s,payload,(size_t)len)){free(payload);return 0;}
    if(masked)for(uint64_t i=0;i<len;i++)payload[i]^=mask[i%4];
    payload[len]='\0';
    if(opcode==0x8){free(payload);return 0;}
    if(opcode==0x9){ /* ping -> pong */
        unsigned char pong[2]={0x8A,(unsigned char)len};
        if(len<126){send_all(s,pong,2);send_all(s,payload,(size_t)len);}
        free(payload);return -1;
    }
    if(opcode!=0x1){free(payload);return -1;}
    memcpy(out,payload,(size_t)len+1);free(payload);return 1;
}

static int register_client(socket_t s, const char *name) {
    int slot=-1;
    mutex_lock(&clients_mutex);
    for(int i=0;i<MAX_CLIENTS;i++)if(!clients[i].active){slot=i;clients[i].socket=s;clients[i].active=1;snprintf(clients[i].name,sizeof(clients[i].name),"%s",name);break;}
    mutex_unlock(&clients_mutex);
    return slot;
}

static void unregister_client(int slot) {
    char name[MAX_NAME+1]="";
    mutex_lock(&clients_mutex);
    if(slot>=0 && slot<MAX_CLIENTS && clients[slot].active){snprintf(name,sizeof(name),"%s",clients[slot].name);clients[slot].active=0;clients[slot].name[0]='\0';}
    mutex_unlock(&clients_mutex);
    if(name[0]){
        char safe[80], event[200];json_escape(name,safe,sizeof(safe));
        snprintf(event,sizeof(event),"{\"type\":\"system\",\"text\":\"%s left the chat\"}",safe);
        broadcast(event);send_presence();
        printf("[-] %s disconnected\n",name);
    }
}

static void make_message(const char *name,const char *text,char *out,size_t cap) {
    char ename[100],etext[2200];
    json_escape(name,ename,sizeof(ename));json_escape(text,etext,sizeof(etext));
    time_t now=time(NULL);struct tm *tmv=localtime(&now);char stamp[32]="";
    if(tmv)strftime(stamp,sizeof(stamp),"%H:%M",tmv);
    snprintf(out,cap,"{\"type\":\"message\",\"name\":\"%s\",\"text\":\"%s\",\"time\":\"%s\"}",ename,etext,stamp);
}

static int parse_http_header(char *request,char *path,size_t pathcap,char *key,size_t keycap) {
    char method[16]="",url[512]="";
    if(sscanf(request,"%15s %511s",method,url)!=2)return 0;
    char *query=strchr(url,'?');
    if(query) *query='\0';
    snprintf(path,pathcap,"%s",url);
    char *k=strstr(request,"Sec-WebSocket-Key:");
    if(k){k+=18;while(*k==' ')k++;char *e=strstr(k,"\r\n");if(e){size_t n=(size_t)(e-k);if(n>=keycap)n=keycap-1;memcpy(key,k,n);key[n]='\0';}}
    return strcmp(method,"GET")==0;
}

static void serve_file(socket_t s,const char *url) {
    char path[512];const char *rel=strcmp(url,"/")==0?"/index.html":url;
    if(strstr(rel,"..")){const char *b="Forbidden";char h[256];snprintf(h,sizeof(h),"HTTP/1.1 403 Forbidden\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",(unsigned long)strlen(b));send_all(s,(unsigned char *)h,strlen(h));send_all(s,(unsigned char *)b,strlen(b));return;}
    snprintf(path,sizeof(path),"public%s",rel);
    FILE *fp=fopen(path,"rb");
    if(!fp){const char *b="Not found";char h[256];snprintf(h,sizeof(h),"HTTP/1.1 404 Not Found\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",(unsigned long)strlen(b));send_all(s,(unsigned char *)h,strlen(h));send_all(s,(unsigned char *)b,strlen(b));return;}
    fseek(fp,0,SEEK_END);long size=ftell(fp);rewind(fp);
    if(size<0||size>2000000){fclose(fp);return;}
    char *data=(char *)malloc((size_t)size+1);if(!data){fclose(fp);return;}
    size_t got=fread(data,1,(size_t)size,fp);fclose(fp);
    const char *type="text/plain; charset=utf-8";
    const char *ext=strrchr(path,'.');
    if(ext&&strcmp(ext,".html")==0)type="text/html; charset=utf-8";
    else if(ext&&strcmp(ext,".css")==0)type="text/css; charset=utf-8";
    else if(ext&&strcmp(ext,".js")==0)type="application/javascript; charset=utf-8";
    char header[512];snprintf(header,sizeof(header),"HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",type,(unsigned long)got);
    send_all(s,(unsigned char *)header,strlen(header));send_all(s,(unsigned char *)data,got);free(data);
}

typedef struct { socket_t socket; } ThreadData;

static THREAD_RETURN client_thread(THREAD_ARG arg) {
    ThreadData *td=(ThreadData *)arg;socket_t s=td->socket;free(td);
    char req[REQUEST_SIZE+1];int total=0;
    while(total<REQUEST_SIZE){int n=(int)recv(s,req+total,REQUEST_SIZE-total,0);if(n<=0){CLOSESOCK(s);THREAD_EXIT;}total+=n;req[total]='\0';if(strstr(req,"\r\n\r\n"))break;}
    req[total]='\0';
    char path[512]="/",key[256]="";
    if(!parse_http_header(req,path,sizeof(path),key,sizeof(key))){CLOSESOCK(s);THREAD_EXIT;}
    if(strcmp(path,"/chat")!=0){serve_file(s,path);CLOSESOCK(s);THREAD_EXIT;}
    if(!key[0]){CLOSESOCK(s);THREAD_EXIT;}
    char combined[300],accept_key[64];
    snprintf(combined,sizeof(combined),"%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11",key);
    if(!sha1_base64((unsigned char *)combined,strlen(combined),accept_key,sizeof(accept_key))){CLOSESOCK(s);THREAD_EXIT;}
    char response[512];snprintf(response,sizeof(response),"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n",accept_key);
    if(!send_all(s,(unsigned char *)response,strlen(response))){CLOSESOCK(s);THREAD_EXIT;}

    /* The browser's first query parameter is the chosen display name. */
    char name[MAX_NAME+1]="Guest";
    char request_method[16]="", request_url[512]="";
    if(sscanf(req,"%15s %511s",request_method,request_url)==2) {
        char *q=strchr(request_url,'?');
        if(q) {
            *q++='\0';
            char *n=strstr(q,"name=");
            if(n) {
                n+=5;
                char enc[100]; size_t ni=0;
                while(n[ni] && n[ni]!='&' && ni<sizeof(enc)-1) { enc[ni]=n[ni]; ni++; }
                enc[ni]='\0';
                url_decode(enc,name,sizeof(name));
            }
        }
    }
    clean_name(name);if(!name[0])strcpy(name,"Guest");
    int slot=register_client(s,name);
    if(slot<0){ws_send_text(s,"{\"type\":\"system\",\"text\":\"Chat is full. Try again later.\"}");CLOSESOCK(s);THREAD_EXIT;}
    printf("[+] %s connected\n",name);
    send_history(s);
    char join[256],safe[80];json_escape(name,safe,sizeof(safe));
    snprintf(join,sizeof(join),"{\"type\":\"system\",\"text\":\"%s joined the chat\"}",safe);
    broadcast(join);send_presence();

    for(;;){
        char incoming[MAX_MESSAGE+1];
        int result=ws_read_frame(s,incoming,sizeof(incoming));
        if(result==0)break;
        if(result<0)continue;
        /* Treat the entire incoming frame as plain text; do not trust client-supplied identity. */
        char *start=incoming;while(*start&&isspace((unsigned char)*start))start++;
        if(!*start)continue;
        if(strlen(start)>MAX_MESSAGE)continue;
        char json[2600];make_message(name,start,json,sizeof(json));history_add(json);broadcast(json);
    }
    unregister_client(slot);CLOSESOCK(s);THREAD_EXIT;
}

int main(void) {
int port = DEFAULT_PORT;

const char *port_env = getenv("PORT");

if (port_env != NULL && *port_env != '\0') {
    int value = atoi(port_env);

    if (value > 0 && value <= 65535) {
        port = value;
    }
}
#ifdef _WIN32
    WSADATA wsa;if(WSAStartup(MAKEWORD(2,2),&wsa)!=0){fprintf(stderr,"Winsock initialization failed.\n");return 1;}
#endif
    mutex_init(&clients_mutex);mutex_init(&history_mutex);
    socket_t server=socket(AF_INET,SOCK_STREAM,0);
    if(server==SOCK_INVALID){fprintf(stderr,"Could not create socket.\n");return 1;}
    int opt=1;
#ifdef _WIN32
    setsockopt(server,SOL_SOCKET,SO_REUSEADDR,(const char *)&opt,sizeof(opt));
#else
    setsockopt(server,SOL_SOCKET,SO_REUSEADDR,&opt,sizeof(opt));
#endif
    struct sockaddr_in addr;
memset(&addr, 0, sizeof(addr));
addr.sin_family = AF_INET;
addr.sin_addr.s_addr = htonl(INADDR_ANY);
addr.sin_port = htons((unsigned short)port);
    if(bind(server,(struct sockaddr *)&addr,sizeof(addr))!=0){fprintf(stderr,"Port %d is busy or cannot be opened.\n",port);CLOSESOCK(server);return 1;}
    if(listen(server,32)!=0){fprintf(stderr,"Listen failed.\n");CLOSESOCK(server);return 1;}
    printf("\n============================================\n");
    printf(" C Real-Time Multi-Client Chat Server\n");
    printf(" Open http://localhost:%d in your browser\n",port);
    printf(" Supports up to %d concurrent clients\n",MAX_CLIENTS);
    printf(" Press Ctrl+C to stop.\n");
    printf("============================================\n\n");
    for(;;){
        socket_t client=accept(server,NULL,NULL);
        if(client==SOCK_INVALID)continue;
        ThreadData *td=(ThreadData *)malloc(sizeof(ThreadData));
        if(!td){CLOSESOCK(client);continue;}td->socket=client;
#ifdef _WIN32
        thread_t th=CreateThread(NULL,0,client_thread,td,0,NULL);
        if(th)CloseHandle(th);else{free(td);CLOSESOCK(client);}
#else
        thread_t th;
        if(pthread_create(&th,NULL,client_thread,td)==0)pthread_detach(th);
        else{free(td);CLOSESOCK(client);}
#endif
    }
    CLOSESOCK(server);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
