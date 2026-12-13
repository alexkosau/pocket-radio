#define UNICODE
#include "audio.h"
#include <winhttp.h>
#include <mmsystem.h>
#include <math.h>
#define MINIMP3_ONLY_MP3
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// The UI, downloader and decoder each own one reference. No network call
// runs on the UI thread, including when a station is switched or stopped.
typedef struct {
    LONG refs;
    HANDLE stop;
    SRWLOCK lock;
    WCHAR url[2049];
    BYTE buf[65536];
    int used,eof;
    Meter meter;
} Stream;
static Stream *active;
static LONG volume=15;
static int fallback=IDLE;
static void release(Stream *s){
    if(!InterlockedDecrement(&s->refs)){CloseHandle(s->stop);HeapFree(GetProcessHeap(),0,s);}
}
static int stopped(Stream *s,int ms){return WaitForSingleObject(s->stop,ms)==WAIT_OBJECT_0;}
void audioVolume(int level){InterlockedExchange(&volume,level);}
void audioStop(void){
    if(active){SetEvent(active->stop);release(active);active=NULL;}
    fallback=IDLE;
}
Meter audioMeter(void){
    Meter v={.state=fallback};
    if(active){AcquireSRWLockShared(&active->lock);v=active->meter;ReleaseSRWLockShared(&active->lock);}
    return v;
}
static void status(Stream *s,int state){
    AcquireSRWLockExclusive(&s->lock);s->meter.state=state;ReleaseSRWLockExclusive(&s->lock);
}
static DWORD WINAPI download(void *arg){
    Stream *s=arg;
    HINTERNET agent=NULL,conn=NULL,req=NULL;
    WCHAR host[260],path[2050],extra[2050];
    URL_COMPONENTS u={.dwStructSize=sizeof(u),.lpszHostName=host,.dwHostNameLength=260,
        .lpszUrlPath=path,.dwUrlPathLength=2050,.lpszExtraInfo=extra,.dwExtraInfoLength=2050};
    DWORD code=0,len=sizeof(code);
    int end=FAILED_NET;
    if(!WinHttpCrackUrl(s->url,0,0,&u)||u.dwUrlPathLength+u.dwExtraInfoLength>=2049)goto done;
    if(!*path)lstrcpyW(path,L"/");
    if(u.dwExtraInfoLength)lstrcatW(path,extra);
    agent=WinHttpOpen(L"PocketRadio/0.2",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,NULL,NULL,0);
    if(!agent)goto done;
    WinHttpSetTimeouts(agent,5000,6000,6000,9000);
    conn=WinHttpConnect(agent,host,u.nPort,0);
    if(!conn||stopped(s,0))goto done;
    req=WinHttpOpenRequest(conn,L"GET",path,NULL,NULL,NULL,u.nScheme==INTERNET_SCHEME_HTTPS?WINHTTP_FLAG_SECURE:0);
    if(!req)goto done;
    DWORD policy=WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    WinHttpSetOption(req,WINHTTP_OPTION_AUTOLOGON_POLICY,&policy,sizeof(policy));
    if(!WinHttpSendRequest(req,L"Icy-MetaData: 0\r\n",-1,NULL,0,0,0)||
       !WinHttpReceiveResponse(req,NULL)||
       !WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&code,&len,NULL)||code!=200)goto done;
    status(s,BUFFERING);
    while(!stopped(s,0)){
        BYTE chunk[4096];DWORD got=0;
        if(!WinHttpReadData(req,chunk,sizeof(chunk),&got))break;
        if(!got){end=ENDED;break;}
        for(;;){
            AcquireSRWLockExclusive(&s->lock);
            if(s->used+got<=sizeof(s->buf)){
                memcpy(s->buf+s->used,chunk,got);s->used+=got;
                ReleaseSRWLockExclusive(&s->lock);break;
            }
            ReleaseSRWLockExclusive(&s->lock);
            if(stopped(s,40))goto done;
        }
    }
done:
    AcquireSRWLockExclusive(&s->lock);s->eof=end;ReleaseSRWLockExclusive(&s->lock);
    if(req)WinHttpCloseHandle(req);
    if(conn)WinHttpCloseHandle(conn);
    if(agent)WinHttpCloseHandle(agent);
    release(s);return 0;
}

// A 512-sample Hann window and radix-2 FFT, grouped into 24 frequency bands.
static void spectrum(short *pcm,int channels,float *bars){
    float re[512],im[512]={0};
    for(int i=0,j=0;i<512;i++){
        float v=(pcm[i*channels]+pcm[i*channels+channels-1])/65536.f;
        re[j]=v*(.5f-.5f*cosf(0.01229586f*i));
        int bit=256;while(j&bit){j^=bit;bit>>=1;}j^=bit;
    }
    for(int n=2;n<=512;n*=2){
        float c=cosf(6.2831853f/n),d=-sinf(6.2831853f/n);
        for(int i=0;i<512;i+=n){
            float x=1,y=0;
            for(int k=i;k<i+n/2;k++){
                int j=k+n/2;
                float a=x*re[j]-y*im[j],b=x*im[j]+y*re[j];
                re[j]=re[k]-a;im[j]=im[k]-b;re[k]+=a;im[k]+=b;
                float z=c*x-d*y;y=d*x+c*y;x=z;
            }
        }
    }
    static const int edges[]={1,2,3,4,5,6,7,8,10,12,15,18,22,27,33,41,50,61,75,92,113,139,171,210,256};
    for(int i=0;i<BANDS;i++){
        float peak=0;
        for(int k=edges[i];k<edges[i+1];k++){
            float p=re[k]*re[k]+im[k]*im[k];if(p>peak)peak=p;
        }
        float val=log10f(1+peak*120)*.19f;
        bars[i]=val>1?1:val;
    }
}
#define QUEUE 7
static DWORD WINAPI render(void *arg){
    Stream *s=arg;
    HWAVEOUT device=NULL;
    WAVEHDR hdr[QUEUE]={0};
    short frames[QUEUE][MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_t decoder={0};mp3dec_init(&decoder);
    BYTE data[32768];int used=0,slot=0,rate=0,ch=0,skipped=0,priming=1,err=NO_AUDIO;
    while(!stopped(s,0)){
        WAVEHDR *h=&hdr[slot];
        if(h->dwFlags&WHDR_PREPARED){
            if(waveOutUnprepareHeader(device,h,sizeof(*h))==WAVERR_STILLPLAYING){
                if(stopped(s,5))break;
                continue;
            }
        }
        AcquireSRWLockExclusive(&s->lock);
        int take=min((int)sizeof(data)-used,s->used),end=s->eof;
        if(take){
            memcpy(data+used,s->buf,take);used+=take;s->used-=take;
            memmove(s->buf,s->buf+take,s->used);
        }
        ReleaseSRWLockExclusive(&s->lock);
        if(used<(priming?16384:4096)&&!end){
            if(!priming){status(s,BUFFERING);priming=1;}
            if(stopped(s,25))break;
            continue;
        }
        if(!used){err=end;break;}
        priming=0;
        mp3dec_frame_info_t info={0};
        short *pcm=frames[slot];
        int samples=mp3dec_decode_frame(&decoder,data,used,pcm,&info);
        if(info.frame_bytes<=0){err=BAD_FORMAT;break;}
        used-=info.frame_bytes;memmove(data,data+info.frame_bytes,used);
        if(!samples){
            skipped+=info.frame_bytes;
            if(skipped>65536){err=BAD_FORMAT;break;}
            continue;
        }
        skipped=0;
        if(!device){
            ch=info.channels;rate=info.hz;
            WAVEFORMATEX fmt={WAVE_FORMAT_PCM,ch,rate,rate*ch*2,ch*2,16,0};
            if(waveOutOpen(&device,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR)break;
        }
        if(ch!=info.channels||rate!=info.hz){err=BAD_FORMAT;break;}
        float bars[BANDS]={0};if(samples>=512)spectrum(pcm,ch,bars);
        int vol=InterlockedCompareExchange(&volume,0,0);
        for(int i=0;i<samples*ch;i++)pcm[i]=(int)pcm[i]*vol/100;
        *h=(WAVEHDR){.lpData=(LPSTR)pcm,.dwBufferLength=samples*ch*2};
        if(waveOutPrepareHeader(device,h,sizeof(*h))||waveOutWrite(device,h,sizeof(*h)))break;
        slot=(slot+1)%QUEUE;
        AcquireSRWLockExclusive(&s->lock);
        s->meter.state=LIVE;s->meter.kbps=info.bitrate_kbps;
        for(int i=0;i<BANDS;i++)s->meter.bars[i]=max(bars[i],s->meter.bars[i]*.91f);
        ReleaseSRWLockExclusive(&s->lock);
    }
    SetEvent(s->stop);
    if(device){
        waveOutReset(device);
        for(int i=0;i<QUEUE;i++)if(hdr[i].dwFlags&WHDR_PREPARED)waveOutUnprepareHeader(device,hdr+i,sizeof(WAVEHDR));
        waveOutClose(device);
    }
    status(s,err);release(s);return 0;
}
void audioStart(const WCHAR *url){
    audioStop();fallback=FAILED_NET;
    Stream *s=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Stream));
    if(!s)return;
    s->stop=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!s->stop){HeapFree(GetProcessHeap(),0,s);return;}
    s->refs=3;s->meter.state=CONNECTING;
    lstrcpynW(s->url,url,2049);active=s;
    HANDLE r=CreateThread(NULL,0,render,s,0,NULL);
    if(!r){release(s);release(s);status(s,NO_AUDIO);return;}
    CloseHandle(r);
    HANDLE t=CreateThread(NULL,0,download,s,0,NULL);
    if(!t){AcquireSRWLockExclusive(&s->lock);s->eof=FAILED_NET;ReleaseSRWLockExclusive(&s->lock);release(s);}
    else CloseHandle(t);
}
