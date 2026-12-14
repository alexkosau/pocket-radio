#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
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
static HFONT bold,small,body;
static int dpi,sort,fav,loading,count,target;
static ID selected,editID;
static WCHAR query[256],path[32768];
static int px(int n){return MulDiv(n,dpi,96);}
static HWND ctl(int id){return GetDlgItem(app,id);}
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
    RECT r;GetClientRect(app,&r);r.bottom=px(143);InvalidateRect(app,&r,FALSE);
}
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
    SendMessageW(list,WM_SETREDRAW,1,0);InvalidateRect(list,NULL,TRUE);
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
static void paint(void){
    PAINTSTRUCT p;HDC out=BeginPaint(app,&p);RECT r;GetClientRect(app,&r);
    int width=r.right,height=px(143),left=px(22),right=width-px(218);
    HDC dc=CreateCompatibleDC(out);HBITMAP bmp=CreateCompatibleBitmap(out,width,height);
    HGDIOBJ prev=SelectObject(dc,bmp);
    COLORREF amber=RGB(255,188,94),mint=RGB(139,222,201),dim=RGB(166,192,191);
    box(dc,0,0,width,height,RGB(17,39,46));SetBkMode(dc,TRANSPARENT);
    label(dc,small,left,px(11),px(270),px(24),mint,L"P O C K E T   /   R A D I O");
    WCHAR statusText[100];
    Text states[]={L"READY",L"CONNECTING...",L"BUFFERING...",L"LIVE",L"CONNECTION FAILED",L"MP3 STREAM REQUIRED",L"AUDIO DEVICE ERROR",L"STREAM ENDED"};
    if(meter.state==LIVE)wsprintfW(statusText,L"LIVE     /     MP3    %d kbps",meter.kbps);
    else lstrcpyW(statusText,states[meter.state]);
    label(dc,small,right,px(11),px(212),px(24),amber,statusText);
    int n=current();WCHAR name[160],url[2049];
    get(n,1,name,160);get(n,4,url,2049);
    int show=playing!=0;
    label(dc,bold,left,px(38),show?right-left-px(12):width-left*2,px(42),RGB(248,250,243),show?playingName:n>=0?name:count?L"Select a station":L"No matching stations");
    label(dc,body,left,px(79),show?right-left-px(12):width-left*2,px(22),dim,show?playingURL:n>=0?url:L"Add a station or change the filter.");
    if(show)for(int i=0;i<BANDS;i++){
        int h=meter.state==LIVE?px(2+(int)(53*meter.bars[i])):px(2);
        box(dc,right+i*px(8),px(96)-h,px(5),h,i>=18?amber:mint);
    }
    int ticks=(width-left*2)/px(7);
    for(int i=0;i<=ticks;i++){
        int h=px(i%5?7:14);
        box(dc,left+i*px(7),px(128)-h,px(1),h,i%5?RGB(64,104,107):mint);
    }
    if(n>=0&&count)box(dc,left+MulDiv(width-left*2,n*2+1,count*2),px(106),px(3),px(28),amber);
    BitBlt(out,0,0,width,height,dc,0,0,SRCCOPY);
    SelectObject(dc,prev);DeleteObject(bmp);DeleteDC(dc);EndPaint(app,&p);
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
    int size=px(16);
    for(int i=0;i<4;i++){
        HICON icon=LoadImageW(inst,MAKEINTRESOURCEW(30+i),IMAGE_ICON,size,size,0);
        if(!icon)continue;
        HIMAGELIST images=ImageList_Create(size,size,ILC_COLOR32,1,1);
        if(images && ImageList_AddIcon(images,icon)>=0){
            BUTTON_IMAGELIST info={images,{px(7),0,px(3),0},BUTTON_IMAGELIST_ALIGN_LEFT};
            if(SendMessageW(ctl(30+i),BCM_SETIMAGELIST,0,(LPARAM)&info))
                transportImages[i]=images;
        }
        if(images && !transportImages[i])ImageList_Destroy(images);
        DestroyIcon(icon);
    }
}
static void layout(void){
    RECT r;GetClientRect(app,&r);int w=r.right,h=r.bottom,m=px(18),y=px(202),bh=px(30);
    int by=px(155);
    int buttonWidth=min(px(82),(w-px(328))/4);
    for(int i=0;i<4;i++)
        MoveWindow(ctl(30+i),m+i*(buttonWidth+px(6)),by,buttonWidth,bh,1);
    MoveWindow(ctl(34),w-px(283),by+px(7),px(56),bh-px(8),1);
    MoveWindow(ctl(35),w-px(228),by+px(2),px(164),bh,1);
    MoveWindow(ctl(36),w-px(58),by+px(7),px(42),bh-px(8),1);
    MoveWindow(ctl(10),m,y,w-px(310),bh,1);
    MoveWindow(ctl(11),w-px(273),y,px(125),bh,1);
    MoveWindow(ctl(12),w-px(142),y,px(124),bh,1);
    MoveWindow(list,m,px(245),w-2*m,h-px(305),1);
    MoveWindow(ctl(14),m,h-px(38),px(110),px(24),1);
    int sizes[]={114,76,100,80},x=w-m;
    for(int i=3;i>=0;i--){x-=px(sizes[i]);MoveWindow(ctl(15+i),x,h-px(46),px(sizes[i]),bh,1);x-=px(8);}
    GetClientRect(list,&r);int span=r.right-px(45);
    ListView_SetColumnWidth(list,0,px(45));ListView_SetColumnWidth(list,1,span/2);
    ListView_SetColumnWidth(list,2,span/4);ListView_SetColumnWidth(list,3,span-span/2-span/4);
    InvalidateRect(app,NULL,TRUE);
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
        HBRUSH bg=GetSysColorBrush(COLOR_WINDOW);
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
        int cols[]={1,4,2,3},limits[]={150,2048,100,100};
        if(editID)SetWindowTextW(h,L"Edit station");
        for(int j=0;j<4;j++){
            alignEdit(GetDlgItem(h,20+j));
            SendDlgItemMessageW(h,20+j,EM_SETLIMITTEXT,limits[j],0);
            if(editID){WCHAR b[2049];get(current(),cols[j],b,2049);SetDlgItemTextW(h,20+j,b);}
        }
        return TRUE;
    }
    if(msg!=WM_COMMAND)return FALSE;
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
    RECT r;GetClientRect(app,&r);r.bottom=px(143);InvalidateRect(app,&r,FALSE);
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
static HFONT font(int sz,int weight){
    return CreateFontW(-px(sz),0,0,0,weight,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
}
static INT_PTR CALLBACK mainDlg(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_INITDIALOG:{
        app=h;list=ctl(13);
        HDC dc=GetDC(h);dpi=GetDeviceCaps(dc,LOGPIXELSX);ReleaseDC(h,dc);
        installIcons(h);
        bold=font(32,650);body=font(15,400);small=font(12,650);
        SendMessageW(list,WM_SETFONT,(WPARAM)body,TRUE);
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
        Text cols[]={L"\x2605",L"Station",L"Genre",L"Country",L"URL"};
        for(int j=0;j<5;j++){
            LVCOLUMNW col={0};col.mask=LVCF_TEXT|LVCF_WIDTH;col.pszText=(WCHAR*)cols[j];
            ListView_InsertColumn(list,j,&col);
        }
        SendMessageW(ctl(10),EM_SETCUEBANNER,TRUE,(LPARAM)L"Search stations, genres or countries");
        SendMessageW(ctl(10),EM_SETLIMITTEXT,255,0);
        SendMessageW(ctl(35),TBM_SETRANGE,TRUE,MAKELONG(0,100));
        SendMessageW(ctl(35),TBM_SETPAGESIZE,0,5);SendMessageW(ctl(35),TBM_SETPOS,TRUE,getVolume());updateLevel();EnableWindow(ctl(32),FALSE);
        CheckDlgButton(h,11,fav);layout();refresh();SetFocus(list);return FALSE;
    }
    case WM_HSCROLL:if((HWND)lp==ctl(35))updateLevel();return TRUE;
    case WM_TIMER:if(wp==1)tick();return TRUE;
    case WM_PAINT:if(list){paint();return TRUE;}break;
    case WM_SIZE:if(list&&wp!=SIZE_MINIMIZED)layout();break;
    case WM_GETMINMAXINFO:if(dpi)((MINMAXINFO*)lp)->ptMinTrackSize=(POINT){px(610),px(480)};return TRUE;
    case WM_COMMAND:
        if(LOWORD(wp)==10&&HIWORD(wp)==EN_CHANGE&&!loading)refresh();
        if(HIWORD(wp)==BN_CLICKED)action(LOWORD(wp));
        return TRUE;
    case WM_NOTIFY:{
        NMHDR *hdr=(NMHDR*)lp;if(hdr->hwndFrom!=list||loading)break;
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
    DeleteObject(body);DeleteObject(bold);DeleteObject(small);shutdownDB();
}

