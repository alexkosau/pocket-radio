#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdint.h>
#include "audio.h"
typedef int64_t ID;
typedef const WCHAR *Text;
extern int startDB(Text,int*,int*,ID*);
extern void shutdownDB(void);
extern Text dbError(void);
extern int remember(int,int,ID);
extern int listStations(int,int);
extern ID saveStation(ID,Text,Text,Text,Text);
extern int modify(ID,int);
static HWND app,list;
extern int getVolume(void),saveVolume(int);
static int level;
static ID playing;
static WCHAR playingName[160],playingURL[2049];
static Meter meter;
static void updateLevel(void);
static HINSTANCE inst;
static HFONT bold,small,body,controlFont;
static int line,headHeight,titleHeight,bodyHeight,captionHeight,statusWidth,contrast;
static int buttonHeight,transportWidth,volumeWidth,percentWidth,filterWidth,addWidth;
static int actions[4],countWidth,minWidth,minHeight;
static int dpi,sort,fav,loading,count,target;
static ID selected,editID;
static WCHAR query[256],path[32768];
static int px(int n){return MulDiv(n,dpi,96);}
static HWND ctl(int id){return GetDlgItem(app,id);}
// Classic system brushes do not follow the user's Windows app mode.
static BOOL dark;
static HWND editWindow;
static HBRUSH panelBrush,fieldBrush;
#define PANEL RGB(32,32,32)
#define FIELD RGB(45,45,45)
#define INK RGB(245,245,245)
#define ACCENT RGB(96,205,255)
static BOOL wantsDark(void){
    DWORD light=1,bytes=sizeof(light);
    return !contrast && RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,NULL,&light,&bytes)==ERROR_SUCCESS && !light;
}
// The header sends its custom-draw notifications to the list, not the dialog.
static LRESULT CALLBACK headerInk(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ref){
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(h,headerInk,id);
    if(dark&&msg==WM_NOTIFY){
        NMCUSTOMDRAW *draw=(NMCUSTOMDRAW*)lp;
        if(draw->hdr.code==NM_CUSTOMDRAW&&draw->hdr.hwndFrom==ListView_GetHeader(h)){
            if(draw->dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
            if(draw->dwDrawStage==CDDS_ITEMPREPAINT){
                SetTextColor(draw->hdc,INK);
                return CDRF_NEWFONT;
            }
        }
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static Text hint;
static LRESULT CALLBACK searchInk(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ref){
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(h,searchInk,id);
    LRESULT result=DefSubclassProc(h,msg,wp,lp);
    if(dark&&msg==WM_PAINT&&hint&&!GetWindowTextLengthW(h)){
        RECT r;SendMessageW(h,EM_GETRECT,0,(LPARAM)&r);
        HDC dc=GetDC(h);
        HGDIOBJ prev=SelectObject(dc,controlFont);
        SetTextColor(dc,RGB(179,179,179));SetBkMode(dc,TRANSPARENT);
        DrawTextW(dc,hint,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        SelectObject(dc,prev);ReleaseDC(h,dc);
    }
    return result;
}
static void styleWindow(HWND h){
    if(!h)return;
    if(FAILED(DwmSetWindowAttribute(h,20,&dark,sizeof(dark))))
        DwmSetWindowAttribute(h,19,&dark,sizeof(dark));
    for(HWND child=GetWindow(h,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)){
        WCHAR cls[64];GetClassNameW(child,cls,64);
        Text theme=!lstrcmpiW(cls,L"Edit")?L"DarkMode_CFD":L"DarkMode_Explorer";
        SetWindowTheme(child,dark?theme:NULL,NULL);
    }
    if(h==app){
        SetWindowTheme(ListView_GetHeader(list),dark?L"DarkMode_ItemsView":NULL,NULL);
        ListView_SetBkColor(list,dark?FIELD:GetSysColor(COLOR_WINDOW));
        ListView_SetTextBkColor(list,dark?FIELD:GetSysColor(COLOR_WINDOW));
        ListView_SetTextColor(list,dark?INK:GetSysColor(COLOR_WINDOWTEXT));
    }
    RedrawWindow(h,NULL,NULL,RDW_FRAME|RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}
static INT_PTR colors(UINT msg,WPARAM wp){
    if(!dark)return FALSE;
    if(msg==WM_CTLCOLORDLG)return (INT_PTR)panelBrush;
    if(msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORSTATIC||msg==WM_CTLCOLORBTN){
        HDC dc=(HDC)wp;
        SetTextColor(dc,INK);
        SetBkColor(dc,msg==WM_CTLCOLOREDIT?FIELD:PANEL);
        return (INT_PTR)(msg==WM_CTLCOLOREDIT?fieldBrush:panelBrush);
    }
    return FALSE;
}
static void fail(HWND h){MessageBoxW(h,dbError(),L"Pocket Radio database",MB_ICONERROR);}
static int current(void){return ListView_GetNextItem(list,-1,LVNI_SELECTED);}
static void get(int i,int col,WCHAR *out,int cap){
    *out=0;if(i>=0)ListView_GetItemText(list,i,col,out,cap);
}
static BOOL liked(int i){WCHAR b[8];get(i,0,b,8);return b[0]==0x2605;}
static int matches(Text s){
    return !query[0] || FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,s,-1,query,-1,NULL,NULL,NULL,0)>=0;
}
void row(ID id,Text name,Text url,Text genre,Text country,int star){
    if(!matches(name)&&!matches(genre)&&!matches(country)&&!matches(url))return;
    LVITEMW item={0};item.mask=LVIF_TEXT|LVIF_PARAM;item.iItem=count;item.lParam=id;
    item.pszText=star?L"\x2605":L"\x2606";
    int n=ListView_InsertItem(list,&item);
    if(n<0)return;
    ListView_SetItemText(list,n,1,(WCHAR*)name);
    ListView_SetItemText(list,n,2,(WCHAR*)genre);
    ListView_SetItemText(list,n,3,(WCHAR*)country);
    ListView_SetItemText(list,n,4,(WCHAR*)url);
    if(id==selected)target=n;
    count++;
}
static void syncSelection(void){
    if(loading)return;
    int n=current();
    LVITEMW it={0};it.iItem=n;it.mask=LVIF_PARAM;
    selected=n>=0&&ListView_GetItem(list,&it)?it.lParam:0;
    for(int j=15;j<=18;j++)EnableWindow(ctl(j),selected!=0);
    SetWindowTextW(ctl(15),liked(n)?L"Unfa&vorite":L"Fa&vorite");
    EnableWindow(ctl(31),selected!=0);EnableWindow(ctl(30),count>0);EnableWindow(ctl(33),count>0);
    RECT r;GetClientRect(app,&r);r.bottom=headHeight;InvalidateRect(app,&r,FALSE);
}
static void sizeColumns(void);
static void refresh(void){
    loading=1;count=0;target=-1;
    SendMessageW(list,WM_SETREDRAW,0,0);ListView_DeleteAllItems(list);
    GetWindowTextW(ctl(10),query,256);
    if(!listStations(sort,fav))fail(app);
    if(count){
        if(target<0)target=0;
        ListView_SetItemState(list,target,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        ListView_EnsureVisible(list,target,FALSE);
    }
    SendMessageW(list,WM_SETREDRAW,1,0);sizeColumns();InvalidateRect(list,NULL,TRUE);
    WCHAR b[64];wsprintfW(b,L"%d station%s",count,count==1?L"":L"s");
    SetWindowTextW(ctl(14),b);
    HWND header=ListView_GetHeader(list);
    for(int j=0;j<4;j++){
        HDITEM h={.mask=HDI_FORMAT};Header_GetItem(header,j,&h);
        h.fmt&=~(HDF_SORTUP|HDF_SORTDOWN);
        if(sort==j+1||sort==j+5)h.fmt|=((sort<=4)^(j==0))?HDF_SORTUP:HDF_SORTDOWN;
        Header_SetItem(header,j,&h);
    }
    loading=0;syncSelection();
}
static void box(HDC dc,int x,int y,int width,int height,COLORREF c){
    RECT r={x,y,x+width,y+height};SetDCBrushColor(dc,c);FillRect(dc,&r,GetStockObject(DC_BRUSH));
}
static void label(HDC dc,HFONT font,int x,int y,int width,int height,COLORREF color,Text s){
    RECT r={x,y,x+width,y+height};SelectObject(dc,font);SetTextColor(dc,color);
    DrawTextW(dc,s,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
}
static COLORREF blend(COLORREF a,COLORREF b,int percent){
    return RGB(GetRValue(a)+MulDiv(GetRValue(b)-GetRValue(a),percent,100),
               GetGValue(a)+MulDiv(GetGValue(b)-GetGValue(a),percent,100),
               GetBValue(a)+MulDiv(GetBValue(b)-GetBValue(a),percent,100));
}
static void paint(void){
    PAINTSTRUCT p;HDC out=BeginPaint(app,&p);RECT r;GetClientRect(app,&r);
    int width=r.right,height=headHeight,left=px(22),right=width-left-statusWidth;
    HDC dc=CreateCompatibleDC(out);HBITMAP bmp=CreateCompatibleBitmap(out,width,height);
    HGDIOBJ prev=SelectObject(dc,bmp);
    // Match the native dialog, including its system high-contrast color pair.
    COLORREF face=dark?PANEL:GetSysColor(COLOR_3DFACE),ink=dark?INK:GetSysColor(COLOR_BTNTEXT);
    COLORREF accent=dark?ACCENT:contrast?ink:GetSysColor(COLOR_HIGHLIGHT);
    COLORREF secondary=contrast?ink:blend(face,ink,72);
    COLORREF ticksMinor=contrast?ink:blend(face,ink,40);
    FillRect(dc,&(RECT){0,0,width,height},dark?panelBrush:GetSysColorBrush(COLOR_3DFACE));
    SetBkMode(dc,TRANSPARENT);
    int top=px(11),titleY=top+captionHeight+px(3),detailY=titleY+titleHeight;
    label(dc,small,left,top,right-left-px(8),captionHeight,secondary,
          right-left<line*13?L"Pocket Radio":L"P O C K E T   /   R A D I O");
    WCHAR statusText[100];
    Text states[]={L"READY",L"CONNECTING...",L"BUFFERING...",L"LIVE",L"CONNECTION FAILED",L"MP3 STREAM REQUIRED",L"AUDIO DEVICE ERROR",L"STREAM ENDED"};
    if(meter.state==LIVE)wsprintfW(statusText,L"LIVE     /     MP3    %d kbps",meter.kbps);
    else lstrcpyW(statusText,states[meter.state]);
    label(dc,small,right,top,statusWidth,captionHeight,ink,statusText);
    int n=current();WCHAR name[160],url[2049];
    get(n,1,name,160);get(n,4,url,2049);
    int show=playing!=0;
    label(dc,bold,left,titleY,show?width-left*2-px(210):width-left*2,titleHeight,ink,show?playingName:n>=0?name:count?L"Select a station":L"No matching stations");
    label(dc,body,left,detailY,show?width-left*2-px(210):width-left*2,bodyHeight,secondary,show?playingURL:n>=0?url:L"Add a station or change the filter.");
    if(show)for(int i=0;i<BANDS;i++){
        int h=meter.state==LIVE?px(2+(int)(53*meter.bars[i])):px(2);
        box(dc,width-left-px(192)+px(8*i),detailY+bodyHeight-px(5)-h,px(5),h,i>=18?ink:accent);
    }
    int ticks=(width-left*2)/px(7);
    for(int i=0;i<=ticks;i++){
        int h=px(i%5?7:14);
        box(dc,left+i*px(7),height-px(15)-h,px(1),h,i%5?ticksMinor:secondary);
    }
    if(n>=0&&count)box(dc,left+MulDiv(width-left*2,n*2+1,count*2),height-px(37),px(3),px(28),accent);
    BitBlt(out,0,0,width,height,dc,0,0,SRCCOPY);
    SelectObject(dc,prev);DeleteObject(bmp);DeleteDC(dc);EndPaint(app,&p);
}
// Reuse the embedded glyphs' alpha masks with a light foreground.
static HICON tint(HICON src,int size,COLORREF color){
    ICONINFO ii;
    if(!GetIconInfo(src,&ii))return src;
    DWORD pixels[32*32];
    BITMAPINFO b={.bmiHeader={sizeof(BITMAPINFOHEADER),size,size,1,32,BI_RGB}};
    HDC dc=GetDC(NULL);
    HICON out=NULL;
    if(size<=32 && GetDIBits(dc,ii.hbmColor,0,size,pixels,&b,DIB_RGB_COLORS)==size){
        for(int i=0;i<size*size;i++){
            DWORD a=pixels[i]>>24;
            pixels[i]=(a<<24)|((a*GetRValue(color)/255)<<16)|
                      ((a*GetGValue(color)/255)<<8)|(a*GetBValue(color)/255);
        }
        if(SetDIBits(dc,ii.hbmColor,0,size,pixels,&b,DIB_RGB_COLORS)==size)
            out=CreateIconIndirect(&ii);
    }
    ReleaseDC(NULL,dc);DeleteObject(ii.hbmColor);DeleteObject(ii.hbmMask);
    if(!out)return src;
    DestroyIcon(src);return out;
}
static HIMAGELIST transportImages[4];

// Keep native themed buttons, captions, accelerators and keyboard focus.
static void installIcons(HWND window){
    const int metrics[2][2]={{SM_CXSMICON,SM_CYSMICON},{SM_CXICON,SM_CYICON}};
    for(int n=0;n<2;n++){
        HICON icon=LoadImageW(inst,MAKEINTRESOURCEW(1),IMAGE_ICON,
            GetSystemMetrics(metrics[n][0]),GetSystemMetrics(metrics[n][1]),LR_SHARED);
        if(icon)SendMessageW(window,WM_SETICON,n?ICON_BIG:ICON_SMALL,(LPARAM)icon);
    }
    int size=max(px(16),min(px(32),line*2/3));
    for(int i=0;i<4;i++){
        HIMAGELIST previous=transportImages[i];
        HICON icon=LoadImageW(inst,MAKEINTRESOURCEW(30+i),IMAGE_ICON,size,size,0);
        if(!icon)continue;
        if(dark||contrast)icon=tint(icon,size,contrast?GetSysColor(COLOR_BTNTEXT):i==1?ACCENT:INK);
        HIMAGELIST images=ImageList_Create(size,size,ILC_COLOR32,1,1);
        if(images && ImageList_AddIcon(images,icon)>=0){
            BUTTON_IMAGELIST info={images,{px(7),0,px(3),0},BUTTON_IMAGELIST_ALIGN_LEFT};
            if(SendMessageW(ctl(30+i),BCM_SETIMAGELIST,0,(LPARAM)&info))
                transportImages[i]=images;
        }
        if(transportImages[i]!=previous){if(previous)ImageList_Destroy(previous);}
        else if(images)ImageList_Destroy(images);
        DestroyIcon(icon);
    }
}
static int measure(HDC dc,Text text){
    SIZE size;
    GetTextExtentPoint32W(dc,text,lstrlenW(text),&size);
    return size.cx;
}
static int lineHeight(HDC dc,HFONT f){
    TEXTMETRICW tm;
    SelectObject(dc,f);
    GetTextMetricsW(dc,&tm);
    return tm.tmHeight;
}
static HFONT derivedFont(LOGFONTW f,int height,int weight){
    f.lfHeight=-height;
    f.lfWeight=weight;
    return CreateFontIndirectW(&f);
}
// Use the system message font. It already includes Windows accessibility scaling.
static void metrics(void){
    NONCLIENTMETRICSW settings={sizeof(settings)};
    if(!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,sizeof(settings),&settings,0))
        GetObjectW(GetStockObject(DEFAULT_GUI_FONT),sizeof(LOGFONTW),&settings.lfMessageFont);
    HIGHCONTRASTW hc={sizeof(hc)};
    contrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0)&&(hc.dwFlags&HCF_HIGHCONTRASTON);
    LOGFONTW f=settings.lfMessageFont;
    int em=max(px(12),abs(f.lfHeight));
    HFONT old[]={controlFont,body,small,bold};
    controlFont=CreateFontIndirectW(&f);
    body=derivedFont(f,max(px(15),em),FW_NORMAL);
    small=derivedFont(f,em,FW_SEMIBOLD);
    bold=derivedFont(f,px(20)+em,FW_SEMIBOLD);
    HDC dc=GetDC(app);
    HGDIOBJ prev=SelectObject(dc,small);
    captionHeight=max(px(24),lineHeight(dc,small));
    statusWidth=max(px(196),measure(dc,L"MP3 STREAM REQUIRED")+px(6));
    statusWidth=max(statusWidth,measure(dc,L"LIVE     /     MP3    320 kbps")+px(6));
    titleHeight=max(px(42),lineHeight(dc,bold));
    bodyHeight=max(px(22),lineHeight(dc,body));
    headHeight=px(56)+captionHeight+titleHeight+bodyHeight;
    line=lineHeight(dc,controlFont);
    buttonHeight=max(px(30),line+px(12));
    transportWidth=px(32)+max(px(16),min(px(32),line*2/3))+max(measure(dc,L"Prev"),max(measure(dc,L"Stop"),measure(dc,L"Next")));
    volumeWidth=measure(dc,L"Volume")+px(14);
    percentWidth=measure(dc,L"100%")+px(9);
    filterWidth=measure(dc,L"Favorites only")+GetSystemMetrics(SM_CXMENUCHECK)+px(22);
    addWidth=max(px(124),measure(dc,L"+  Add station")+px(30));
    countWidth=measure(dc,L"9999 stations")+px(12);
    int footer=countWidth+px(68);
    Text names[]={L"Unfavorite",L"Edit",L"Copy URL",L"Delete"};
    int base[]={114,76,100,80};
    for(int i=0;i<4;i++){
        actions[i]=max(px(base[i]),measure(dc,names[i])+px(32));
        footer+=actions[i];
    }
    minWidth=max(px(594),max(footer,4*transportWidth+volumeWidth+percentWidth+px(170)));
    minWidth=max(minWidth,filterWidth+addWidth+px(80)+measure(dc,L"Search stations"));
    minHeight=headHeight+3*buttonHeight+px(86)+3*bodyHeight;
    SelectObject(dc,prev);ReleaseDC(app,dc);
    for(int id=10;id<=36;id++){
        HWND child=ctl(id);
        if(child)SendMessageW(child,WM_SETFONT,(WPARAM)(child==list?body:controlFont),TRUE);
    }
    for(int i=0;i<4;i++)if(old[i])DeleteObject(old[i]);
}
static void layout(void){
    RECT r;GetClientRect(app,&r);
    int w=r.right,h=r.bottom,m=px(18),bh=buttonHeight,gap=px(8);
    int by=headHeight+px(12),y=by+bh+px(15),bottom=h-bh-px(16);
    int buttons=max(transportWidth,min(px(82),(w-volumeWidth-percentWidth-px(240))/4));
    for(int i=0;i<4;i++)
        MoveWindow(ctl(30+i),m+i*(buttons+px(6)),by,buttons,bh,TRUE);
    int slider=min(px(164),w-2*m-4*buttons-volumeWidth-percentWidth-px(36));
    int x=w-m-percentWidth,ty=by+(bh-line)/2;
    MoveWindow(ctl(36),x,ty,percentWidth,line,TRUE);
    x-=slider+gap;
    MoveWindow(ctl(35),x,by+(bh-px(26))/2,slider,px(26),TRUE);
    MoveWindow(ctl(34),x-volumeWidth,ty,volumeWidth,line,TRUE);
    x=w-m-addWidth;
    MoveWindow(ctl(12),x,y,addWidth,bh,TRUE);
    x-=filterWidth+gap;
    MoveWindow(ctl(11),x,y,filterWidth,bh,TRUE);
    int searchWidth=x-m-px(14);
    MoveWindow(ctl(10),m,y+px(2),searchWidth,bh-px(4),TRUE);
    hint=searchWidth<line*17?L"Search stations":L"Search stations, genres or countries";
    SendMessageW(ctl(10),EM_SETCUEBANNER,TRUE,(LPARAM)(dark?L"":hint));
    int listTop=y+bh+px(13);
    MoveWindow(list,m,listTop,w-2*m,max(1,bottom-px(14)-listTop),TRUE);
    x=w-m;
    for(int i=3;i>=0;i--){x-=actions[i];MoveWindow(ctl(15+i),x,bottom,actions[i],bh,TRUE);x-=gap;}
    MoveWindow(ctl(14),m,bottom+(bh-line)/2,x-m,line,TRUE);
    sizeColumns();
    InvalidateRect(app,NULL,TRUE);
}
static void sizeColumns(void){
    RECT r;
    GetClientRect(list,&r);
    int star=max(px(45),bodyHeight+px(24)),span=max(0,r.right-star);
    ListView_SetColumnWidth(list,0,star);ListView_SetColumnWidth(list,1,span/2);
    ListView_SetColumnWidth(list,2,span/4);ListView_SetColumnWidth(list,3,span-span/2-span/4);
}
static void fitWindow(void){
    RECT outer,client;
    GetWindowRect(app,&outer);GetClientRect(app,&client);
    MONITORINFO mi={sizeof(mi)};
    GetMonitorInfoW(MonitorFromWindow(app,MONITOR_DEFAULTTONEAREST),&mi);
    RECT area=mi.rcWork;
    int width=outer.right-outer.left,height=outer.bottom-outer.top;
    int dw=width-client.right,dh=height-client.bottom;
    int wantW=max(width,minWidth+dw+max(0,line-px(15))*10);
    int wantH=max(height,minHeight+dh+max(0,line-px(15))*13);
    wantW=min(wantW,area.right-area.left);
    wantH=min(wantH,area.bottom-area.top);
    if(!IsZoomed(app)&&!IsIconic(app)&&(width!=wantW||height!=wantH))
        SetWindowPos(app,NULL,max(area.left,min(area.right-wantW,outer.left+(width-wantW)/2)),
            max(area.top,min(area.bottom-wantH,outer.top+(height-wantH)/2)),
            wantW,wantH,SWP_NOZORDER|SWP_NOACTIVATE);
    if(!IsIconic(app))layout();
}
// Keep native single-line behavior (including paste, Tab and Enter).
// Center the client area inside the border after Windows measures the theme.
static LRESULT CALLBACK centerEdit(HWND edit,UINT msg,WPARAM wp,LPARAM lp,
                                   UINT_PTR id,DWORD_PTR data){
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(edit,centerEdit,id);
    LRESULT result=DefSubclassProc(edit,msg,wp,lp);
    if(msg==WM_NCHITTEST && result==HTBORDER)return HTCLIENT; // Clickable vertical padding
    if(msg==WM_NCCALCSIZE){
        RECT *r=wp?&((NCCALCSIZE_PARAMS*)lp)->rgrc[0]:(RECT*)lp;
        int extra=r->bottom-r->top-LOWORD(data);
        if(extra>0){
            r->top+=extra/2;
            r->bottom-=extra-extra/2;
        }
    }
    if(msg==WM_NCPAINT){
        // Fill only the newly exposed padding, leaving the themed frame intact.
        RECT window,client;
        GetWindowRect(edit,&window);
        GetClientRect(edit,&client);
        MapWindowPoints(edit,NULL,(POINT*)&client,2);
        OffsetRect(&client,-window.left,-window.top);
        RECT top=client,bottom=client;
        top.bottom=client.top;
        top.top-=HIWORD(data)/2;
        bottom.top=client.bottom;
        bottom.bottom+=(HIWORD(data)+1)/2;
        HDC dc=GetWindowDC(edit);
        HBRUSH bg=dark?fieldBrush:GetSysColorBrush(COLOR_WINDOW);
        FillRect(dc,&top,bg);
        FillRect(dc,&bottom,bg);
        ReleaseDC(edit,dc);
    }
    return result;
}
static void alignEdit(HWND edit){
    HDC dc=GetDC(edit);
    HGDIOBJ old=SelectObject(dc,(HFONT)SendMessageW(edit,WM_GETFONT,0,0));
    TEXTMETRICW tm;
    BOOL measured=GetTextMetricsW(dc,&tm);
    SelectObject(dc,old);
    ReleaseDC(edit,dc);
    RECT r;
    GetClientRect(edit,&r);
    if(measured && r.bottom>tm.tmHeight &&
       SetWindowSubclass(edit,centerEdit,1,MAKELONG(tm.tmHeight,r.bottom-tm.tmHeight)))
        SetWindowPos(edit,NULL,0,0,0,0,SWP_FRAMECHANGED|SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
}
static INT_PTR CALLBACK editor(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_INITDIALOG){
        editWindow=h;styleWindow(h);
        int cols[]={1,4,2,3},limits[]={150,2048,100,100};
        if(editID)SetWindowTextW(h,L"Edit station");
        for(int j=0;j<4;j++){
            alignEdit(GetDlgItem(h,20+j));
            SendDlgItemMessageW(h,20+j,EM_SETLIMITTEXT,limits[j],0);
            if(editID){WCHAR b[2049];get(current(),cols[j],b,2049);SetDlgItemTextW(h,20+j,b);}
        }
        return TRUE;
    }
    if(msg==WM_DESTROY)editWindow=NULL;
    if(msg!=WM_COMMAND)return colors(msg,wp);
    if(LOWORD(wp)==IDCANCEL){EndDialog(h,0);return TRUE;}
    if(LOWORD(wp)!=IDOK)return FALSE;
    WCHAR name[151],url[2049],genre[101],country[101];
    GetDlgItemTextW(h,20,name,151);GetDlgItemTextW(h,21,url,2049);
    GetDlgItemTextW(h,22,genre,101);GetDlgItemTextW(h,23,country,101);
    int prefix=CompareStringOrdinal(url,8,L"https://",8,TRUE)==CSTR_EQUAL?8:
        CompareStringOrdinal(url,7,L"http://",7,TRUE)==CSTR_EQUAL?7:0;
    int valid=prefix&&url[prefix]&&url[prefix]!=L'/';
    for(int i=0;url[i];i++)if(url[i]<=32)valid=0;
    int nonspace=0;for(int i=0;name[i];i++)if(name[i]>32)nonspace=1;
    if(!nonspace||!valid){
        MessageBoxW(h,L"Enter a station name and an HTTP or HTTPS stream URL without spaces.",L"Check station",MB_ICONWARNING);
        return TRUE;
    }
    ID id=saveStation(editID,name,url,genre,country);
    if(!id){fail(h);return TRUE;}
    selected=id;EndDialog(h,1);return TRUE;
}
static void copyURL(void){
    WCHAR url[2049];get(current(),4,url,2049);
    SIZE_T bytes=(lstrlenW(url)+1)*sizeof(WCHAR);
    HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,bytes);if(!mem)return;
    WCHAR *dst=GlobalLock(mem);if(!dst){GlobalFree(mem);return;}
    lstrcpyW(dst,url);GlobalUnlock(mem);
    if(OpenClipboard(app)){
        if(EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,mem))mem=NULL;
        CloseClipboard();
    }
    if(mem)GlobalFree(mem);else SetWindowTextW(ctl(14),L"URL copied");
}
static void updateLevel(void){
    level=SendMessageW(ctl(35),TBM_GETPOS,0,0);audioVolume(level);
    WCHAR txt[12];wsprintfW(txt,L"%d%%",level);SetWindowTextW(ctl(36),txt);
}
static void tick(void){
    meter=audioMeter();if(meter.state>=FAILED_NET)KillTimer(app,1);
    EnableWindow(ctl(32),playing!=0);
    RECT r;GetClientRect(app,&r);r.bottom=headHeight;InvalidateRect(app,&r,FALSE);
}
static void stopPlaying(void){
    if(GetFocus()==ctl(32))SetFocus(list);KillTimer(app,1);audioStop();playing=0;tick();
}
static void play(int direction){
    int n=current();if(!count)return;
    if(direction){
        n=n<0?0:(n+direction+count)%count;
        ListView_SetItemState(list,n,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        ListView_EnsureVisible(list,n,FALSE);syncSelection();
    }
    if(!selected)return;
    get(n,1,playingName,160);get(n,4,playingURL,2049);playing=selected;
    audioStart(playingURL);tick();SetTimer(app,1,50,NULL);
}
static void action(int cmd){
    if(cmd==32){stopPlaying();return;}
    if(cmd==30||cmd==31||cmd==33||cmd==IDOK){play(cmd==30?-1:cmd==33?1:0);return;}
    if(cmd==11){fav=IsDlgButtonChecked(app,11)==BST_CHECKED;refresh();return;}
    if(cmd==12||(cmd==16&&selected)){
        editID=cmd==12?0:selected;
        if(DialogBoxW(inst,MAKEINTRESOURCEW(101),app,editor)==1){
            if(editID&&playing==editID)stopPlaying();
            if(!editID){fav=0;CheckDlgButton(app,11,0);}
            loading=1;SetWindowTextW(ctl(10),L"");loading=0;refresh();
        }
        SetFocus(list);return;
    }
    if(!selected)return;
    if(cmd==17)copyURL();
    if(cmd==15||cmd==18){
        if(cmd==18&&MessageBoxW(app,L"Delete the selected station from your library?",L"Delete station",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return;
        if(!modify(selected,cmd==18))fail(app);else {if(cmd==18&&playing==selected)stopPlaying();refresh();}
        SetFocus(list);
    }
}
static INT_PTR CALLBACK mainDlg(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    INT_PTR brush=colors(msg,wp);if(brush)return brush;
    switch(msg){
    case WM_INITDIALOG:{
        app=h;list=ctl(13);
        HDC dc=GetDC(h);dpi=GetDeviceCaps(dc,LOGPIXELSX);ReleaseDC(h,dc);
        panelBrush=CreateSolidBrush(PANEL);fieldBrush=CreateSolidBrush(FIELD);
        metrics();dark=wantsDark();installIcons(h);
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
        Text cols[]={L"\x2605",L"Station",L"Genre",L"Country",L"URL"};
        for(int j=0;j<5;j++){
            LVCOLUMNW col={0};col.mask=LVCF_TEXT|LVCF_WIDTH;col.pszText=(WCHAR*)cols[j];
            ListView_InsertColumn(list,j,&col);
        }
        SetWindowSubclass(list,headerInk,1,0);
        SetWindowSubclass(ctl(10),searchInk,1,0);
        SendMessageW(ctl(10),EM_SETLIMITTEXT,255,0);
        SendMessageW(ctl(35),TBM_SETRANGE,TRUE,MAKELONG(0,100));
        SendMessageW(ctl(35),TBM_SETPAGESIZE,0,5);SendMessageW(ctl(35),TBM_SETPOS,TRUE,getVolume());updateLevel();EnableWindow(ctl(32),FALSE);
        CheckDlgButton(h,11,fav);styleWindow(h);fitWindow();refresh();SetFocus(list);return FALSE;
    }
    case WM_HSCROLL:if((HWND)lp==ctl(35))updateLevel();return TRUE;
    case WM_TIMER:
        if(wp==1)tick();
        if(wp==2){KillTimer(h,2);metrics();dark=wantsDark();styleWindow(h);styleWindow(editWindow);installIcons(h);fitWindow();}
        return TRUE;
    case WM_PAINT:if(list){paint();return TRUE;}break;
    case WM_SETTINGCHANGE:case WM_THEMECHANGED:case WM_SYSCOLORCHANGE:
        if(controlFont)SetTimer(h,2,100,NULL);
        break;
    case WM_SIZE:if(controlFont&&wp!=SIZE_MINIMIZED)layout();break;
    case WM_SHOWWINDOW:if(wp&&controlFont)layout();break;
    case WM_GETMINMAXINFO:if(minWidth){
        RECT r={0,0,minWidth,minHeight};
        AdjustWindowRectEx(&r,GetWindowLongW(h,GWL_STYLE),FALSE,GetWindowLongW(h,GWL_EXSTYLE));
        ((MINMAXINFO*)lp)->ptMinTrackSize=(POINT){r.right-r.left,r.bottom-r.top};
        return TRUE;
    }break;
    case WM_COMMAND:
        if(LOWORD(wp)==10&&HIWORD(wp)==EN_CHANGE&&!loading)refresh();
        if(HIWORD(wp)==BN_CLICKED)action(LOWORD(wp));
        return TRUE;
    case WM_NOTIFY:{
        NMHDR *hdr=(NMHDR*)lp;
        if(dark&&hdr->idFrom==35&&hdr->code==NM_CUSTOMDRAW){
            NMCUSTOMDRAW *d=(NMCUSTOMDRAW*)lp;
            if(d->dwDrawStage==CDDS_PREPAINT){
                SetWindowLongPtrW(h,DWLP_MSGRESULT,CDRF_NOTIFYITEMDRAW);return TRUE;
            }
            if(d->dwDrawStage==CDDS_ITEMPREPAINT&&d->dwItemSpec==TBCD_CHANNEL){
                RECT r=d->rc;
                box(d->hdc,r.left,r.top,r.right-r.left,r.bottom-r.top,RGB(145,145,145));
                box(d->hdc,r.left,r.top,MulDiv(r.right-r.left,level,100),r.bottom-r.top,ACCENT);
                SetWindowLongPtrW(h,DWLP_MSGRESULT,CDRF_SKIPDEFAULT);return TRUE;
            }
        }
        if(hdr->hwndFrom!=list||loading)break;
        if(hdr->code==LVN_ITEMCHANGED)syncSelection();
        if(hdr->code==LVN_COLUMNCLICK){
            int col=((NMLISTVIEW*)lp)->iSubItem+1;
            if(col<=4){sort=(sort==col)?col+4:col;refresh();}
        }
        if(hdr->code==NM_DBLCLK&&((NMITEMACTIVATE*)lp)->iSubItem>0)PostMessageW(h,WM_COMMAND,31,0);
        if(hdr->code==NM_CLICK){
            NMITEMACTIVATE *hit=(NMITEMACTIVATE*)lp;
            if(hit->iItem>=0&&hit->iSubItem==0)PostMessageW(h,WM_COMMAND,15,0);
        }
        break;
    }
    case WM_CLOSE:stopPlaying();if(!saveVolume(level))fail(h);if(!remember(sort,fav,selected))fail(h);DestroyWindow(h);return TRUE;
    case WM_DESTROY:PostQuitMessage(0);return TRUE;
    }
    return FALSE;
}
void runUI(void){
    inst=GetModuleHandleW(NULL);
    INITCOMMONCONTROLSEX ic={sizeof(ic),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};
    InitCommonControlsEx(&ic);
    DWORD n=GetModuleFileNameW(NULL,path,32768);
    if(!n||n>=32768)return;
    while(n&&path[n-1]!=L'\\')n--;
    if(n>=32750)return;
    lstrcpyW(path+n,L"PocketRadio.db");
    if(!startDB(path,&sort,&fav,&selected)){fail(NULL);shutdownDB();return;}
    if(!CreateDialogW(inst,MAKEINTRESOURCEW(100),NULL,mainDlg)){
        MessageBoxW(NULL,L"Could not create the library window.",L"Pocket Radio",MB_ICONERROR);shutdownDB();return;
    }
    ShowWindow(app,SW_SHOW);
    MSG m;
    while(GetMessageW(&m,NULL,0,0)>0){
        if(m.message==WM_KEYDOWN){
            if(GetKeyState(VK_CONTROL)<0){
                if(m.wParam=='F'){SetFocus(ctl(10));SendMessageW(ctl(10),EM_SETSEL,0,-1);continue;}
                if(m.wParam=='N'){action(12);continue;}
            }
            if(m.wParam==VK_ESCAPE){SetWindowTextW(ctl(10),L"");SetFocus(list);continue;}
            if(m.hwnd==list){
                if(m.wParam==VK_DELETE){action(18);continue;}
                if(m.wParam==VK_RETURN){action(31);continue;}
                if(m.wParam==VK_F2){action(16);continue;}
                if(m.wParam==VK_SPACE){action(15);continue;}
            }
        }
        if(!IsDialogMessageW(app,&m)){TranslateMessage(&m);DispatchMessageW(&m);}
    }
    for(int i=0;i<4;i++)if(transportImages[i])ImageList_Destroy(transportImages[i]);
    DeleteObject(panelBrush);DeleteObject(fieldBrush);
    DeleteObject(controlFont);DeleteObject(body);DeleteObject(bold);DeleteObject(small);shutdownDB();
}

