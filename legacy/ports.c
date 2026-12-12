#define STRICT
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <io.h>

enum { PC=100, KIND, PLACE, TIP, NOTE, RUN, PASS, FAIL, SKIP, LOG, REMOVE, SAVE };
#include "lpt.h"
#include "baud.h"
#ifdef __386__
#include "usbports.h"
#endif
enum { COM1_TEST, COM2_TEST, COM3_TEST, COM4_TEST, DISK, PARALLEL, DIN5 };
static const char *names[] = {
    "COM1","COM2","COM3","COM4","USB / disk","LPT","DIN-5 keyboard","PS/2 keyboard",
    "PS/2 mouse","Video","Audio","Ethernet","Other"
};
static const char *tips[] = {
    "Enter a drive letter (E:) in Connector. Run writes, closes, reads and deletes a new 4 KB file.",
    "Enter LPT base address (0378, 0278 or 03BC) in Connector. Attach PortTest DB-25M plug only. Tests D0-D4.",
    "Connect with power off. Type 12345 in Notes using only the DIN-5 keyboard, then click Run test.",
    "Connect before power-on. Type a sample in Notes using only the keyboard under test.",
    "Connect before power-on. Check movement and both buttons in Windows. Record observations.",
    "Connect a monitor. Check the picture and colours. Record mode and result.",
    "Play a sound through the selected output or record from the input. Record observations.",
    "Transfer a file over this adapter. Record link status and transfer result.",
    "Identify the connector and describe your test in Notes."
};
static HWND win;
static int kind, dirty;
static char line[384];

static void alert(const char *text) {
    MessageBox(win,text,"PortTest",MB_OK);
}

static int confirm(const char *text) {
    return MessageBox(win,text,"PortTest",MB_YESNO|MB_DEFBUTTON2)==IDYES;
}

static int loopback(const char *name, char *detail, DWORD baud) {
    DCB config,actual;
    unsigned char tx[512],rx[512];
    DWORD start,elapsed=0;
    int i, result=SKIP;
    memset(&config,0,sizeof(config));
    config.fBinary=1;
#ifndef __386__
    if(baud>=0xff00UL) {
        strcpy(detail,"Speed unsupported by Win16 test");
        return SKIP;
    }
#endif
    config.BaudRate=baud;
    config.ByteSize=8;
    for(i=0;i<512;i++) tx[i]=(unsigned char)(i*73+41);
    strcpy(detail,"Cannot open or configure port");
#ifdef __386__
    {
        HANDLE port=CreateFile(name,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);
        DWORD n;
        COMMTIMEOUTS limits={0,0,0,0,0};
        DCB original;
        int configured;
        limits.ReadTotalTimeoutConstant=limits.WriteTotalTimeoutConstant=serialTimeout(baud);
        if(port==INVALID_HANDLE_VALUE) return SKIP;
        config.DCBlength=sizeof(config);
        original.DCBlength=actual.DCBlength=sizeof(DCB);
        configured=GetCommState(port,&original) && SetCommState(port,&config);
        if(configured && GetCommState(port,&actual) && actual.BaudRate==baud &&
           SetCommTimeouts(port,&limits) &&
           PurgeComm(port,PURGE_RXCLEAR|PURGE_TXCLEAR)) {
            result=FAIL;
            start=GetTickCount();
            if(WriteFile(port,tx,512,&n,NULL) && n==512 &&
               ReadFile(port,rx,512,&n,NULL) && n==512 && !memcmp(tx,rx,512))
                result=PASS;
        }
        if(result==PASS) elapsed=GetTickCount()-start;
        if(configured) SetCommState(port,&original);
        CloseHandle(port);
    }
#else
    {
        int port=OpenComm(name,1024,1024);
        int received=0,n;
        if(port<0) return SKIP;
        config.Id=(BYTE)port;
        if(SetCommState(&config)==0 && GetCommState(port,&actual)==0 &&
           actual.BaudRate==baud && FlushComm(port,1)==0) {
            result=FAIL;
            start=GetTickCount();
            if(WriteComm(port,tx,512)==512) {
                while(received<512 && GetTickCount()-start<serialTimeout(baud)) {
                    n=ReadComm(port,rx+received,512-received);
                    if(n<0) break;
                    received+=n;
                    Yield();
                }
                if(received==512 && !memcmp(tx,rx,512)) result=PASS;
            }
        }
        if(result==PASS) elapsed=GetTickCount()-start;
        CloseComm(port);
    }
#endif
    if(result!=SKIP) sprintf(detail,"TX-RX %lu bit/s 8N1, 512 bytes",baud);
    if(result==PASS && elapsed)
        sprintf(detail+strlen(detail),", %lu B/s",512000UL/elapsed);
    return result;
}

static int diskTest(char letter,char *detail) {
    static unsigned char tx[4096],rx[4096];
    char path[]="X:\\PT0000.TMP";
    int fd=-1,i,ok;
    unsigned writes=0,reads=0;
    DWORD start,writeMs,readMs;
    char writeRate[24]="n/a",readRate[24]="n/a";
    path[0]=letter;
    for(i=0;i<10 && fd<0;i++) {
        path[8]=(char)('0'+i);
        fd=open(path,O_BINARY|O_CREAT|O_EXCL|O_WRONLY,S_IREAD|S_IWRITE);
    }
    if(fd<0) {
        strcpy(detail,"Cannot create temporary file");
        return SKIP;
    }
    for(i=0;i<4096;i++) tx[i]=(unsigned char)(i*73+i/256);
    /* Repeat on the same small file to span several Win16 clock ticks. */
    start=GetTickCount();
    do {
        ok=write(fd,tx,sizeof(tx))==sizeof(tx);
        if(close(fd)!=0) ok=0;
        writes++;
        writeMs=GetTickCount()-start;
        if(!ok || writeMs>=300 || writes>=2048) break;
        fd=open(path,O_BINARY|O_WRONLY);
        if(fd<0) ok=0;
    } while(ok);
    start=GetTickCount();
    while(ok) {
        fd=open(path,O_BINARY|O_RDONLY);
        if(fd<0) {
            ok=0;
            break;
        }
        ok=read(fd,rx,sizeof(rx))==sizeof(rx) && !memcmp(tx,rx,sizeof(tx));
        close(fd);
        reads++;
        readMs=GetTickCount()-start;
        if(readMs>=300 || reads>=2048) break;
    }
    if(ok) {
        if(writeMs) sprintf(writeRate,"%lu",4000UL*writes/writeMs);
        if(readMs) sprintf(readRate,"%lu",4000UL*reads/readMs);
        sprintf(detail,"4 KiB file, write %s KiB/s, read %s KiB/s (cache possible)",writeRate,readRate);
    } else strcpy(detail,"4 KiB file test failed");
    if(remove(path)) {
        strcat(detail,", remove ");
        strcat(detail,path);
    }
    return ok ? PASS : FAIL;
}

static void record(int action) {
    char place[41],note[65],detail[128]="Manual",stamp[24];
    int index;
    time_t now;
    GetDlgItemText(win,PLACE,place,sizeof(place));
    GetDlgItemText(win,NOTE,note,sizeof(note));
    if(action==RUN && kind==DIN5) {
        if(!note[0]) {
            alert("Type 12345 in Notes using the DIN-5 keyboard.");
            SetFocus(GetDlgItem(win,NOTE));
            return;
        }
        action=strcmp(note,"12345")==0 ? PASS : FAIL;
        strcpy(detail,"Keyboard input sample 12345");
        note[0]=0;
    } else if(action==RUN && kind==PARALLEL) {
        int base=lptBase(place);
        LptResult result;
        if(!base) {
            alert("Enter the LPT I/O base in hex: 0378, 0278 or 03BC.");
            return;
        }
        sprintf(line,"LPT %04Xh idle with PortTest plug only? Send 32 bytes?",base);
        if(!confirm(line)) return;
        if(!openLpt()) {
            action=SKIP;
            strcpy(detail,"Print simulation: InpOut driver unavailable");
        } else {
            action=testLpt(base,&result);
            closeLpt();
            if(action==SKIP) strcpy(detail,"LPT registers unavailable");
            else sprintf(detail,"Print simulation D0-D4: %d/32 OK",result.matched);
            if(action==FAIL) sprintf(detail+strlen(detail),", first error: expected %02Xh, got %02Xh",result.expected,result.actual);
        }
    } else if(action==RUN && kind<DISK) {
        char test[96];
        DWORD saved=savedBaud(names[kind]);
        if(saved) sprintf(line,"%s: Windows %lu bit/s. Run TX-RX loopback with plug, 8N1?",names[kind],saved);
        else sprintf(line,"%s: Windows speed unknown. Test with plug at 9600 bit/s, 8N1?",names[kind]);
        if(!confirm(line)) return;
        action=loopback(names[kind],test,saved ? saved : 9600);
        if(saved) sprintf(detail,"Windows %lu bit/s, %s",saved,test);
        else sprintf(detail,"Windows speed unknown, %s",test);
    } else if(action==RUN && kind==DISK) {
        place[0]=(char)toupper((unsigned char)place[0]);
        if(place[0]<'A'||place[0]>'Z'||strcmp(place+1,":")) {
            alert("Enter drive letter and colon, e.g. E:");
            return;
        }
        sprintf(line,"Create a temporary file on %s ?",place);
        if(!confirm(line)) return;
        action=diskTest(place[0],detail);
    } else if(action==SKIP) {
        strcpy(detail,"Skipped");
    } else if(!note[0]) {
        alert("Describe the manual check in Notes.");
        return;
    }
    now=time(NULL);
    strftime(stamp,sizeof(stamp),"%Y-%m-%d %H:%M",localtime(&now));
    sprintf(line,"%-4s  %-14s %s  %s  %s  %s",action==PASS?"PASS":action==FAIL?"FAIL":"SKIP",
            names[kind],place,stamp,detail,note);
    index=(int)SendDlgItemMessage(win,LOG,LB_ADDSTRING,0,(LPARAM)line);
    if(index<0) {
        alert("Cannot add result.");
        return;
    }
    dirty=1;
    SendDlgItemMessage(win,LOG,LB_SETCURSEL,index,0);
    SetDlgItemText(win,NOTE,"");
    alert(line);
}

static void saveReport(void) {
    OPENFILENAME save;
    char path[260]="REPORT.TXT";
    FILE *out;
    int i,error,count=(int)SendDlgItemMessage(win,LOG,LB_GETCOUNT,0,0);
    if(!count) {
        alert("Add results first.");
        return;
    }
    memset(&save,0,sizeof(save));
    save.lStructSize=sizeof(save);
#ifdef OPENFILENAME_SIZE_VERSION_400
    save.lStructSize=OPENFILENAME_SIZE_VERSION_400;
#endif
    save.hwndOwner=win;
    save.lpstrFile=path;
    save.nMaxFile=sizeof(path);
    save.lpstrFilter="Text (*.TXT)\0*.TXT\0";
    save.lpstrDefExt="TXT";
    save.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if(!GetSaveFileName(&save)) {
        if(CommDlgExtendedError()) alert("Save dialog error.");
        return;
    }
    out=fopen(path,"wt");
    if(!out) {
        alert("Cannot write report.");
        return;
    }
    GetDlgItemText(win,PC,line,64);
    fprintf(out,"PORTTEST - PC PORT DIAGNOSTICS\nComputer: %s\n\n",line);
    for(i=0;i<count;i++) {
        char *p=line;
        SendDlgItemMessage(win,LOG,LB_GETTEXT,i,(LPARAM)line);
        while(strlen(p)>72) {
            int width=72;
            while(width>0 && p[width]!=' ') width--;
            if(!width) width=72;
            fprintf(out,"%.*s\n",width,p);
            p+=width;
            while(*p==' ') p++;
        }
        fprintf(out,"%s\n\n",p);
    }
    fputs("Technician: ___________________   Signature: ______________\n",out);
    error=ferror(out);
    if(fclose(out)||error) alert("Report write failed.");
    else {
        dirty=0;
        alert("Saved. Open the TXT file in Notepad and choose File > Print.");
    }
}

enum { PLACE_LABEL=130, NOTES_LABEL, MANUAL };

static void showActions(void) {
    int manual=kind>DIN5 || IsDlgButtonChecked(win,MANUAL);
    ShowWindow(GetDlgItem(win,MANUAL),kind>DIN5 ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(win,RUN),manual ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(win,PASS),manual ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(win,FAIL),manual ? SW_SHOW : SW_HIDE);
    SetDlgItemText(win,NOTES_LABEL,manual ? "Notes - describe the manual test" :
        kind==DIN5 ? "Notes - type 12345" : "Notes (optional)");
}

static void selectTest(void) {
    kind=(int)SendDlgItemMessage(win,KIND,LB_GETCURSEL,0,0);
    SetDlgItemText(win,PLACE,"");
    SetDlgItemText(win,NOTE,"");
    SetDlgItemText(win,TIP,kind<DISK ?
        "Run with a TX-RX loopback plug only. Pass and Fail record manual observations." : tips[kind-DISK]);
    SetDlgItemText(win,PLACE_LABEL,kind==DISK ? "Connector - drive letter (E:)" :
        kind==PARALLEL ? "Connector - LPT address (hex)" : "Connector / location (optional)");
    CheckDlgButton(win,MANUAL,0);
    showActions();
    SetDlgItemText(win,RUN,kind==PARALLEL ? "Simulate print" : "Run test");
}

BOOL CALLBACK __export dialog(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    int i,id,code;
    if(msg==WM_INITDIALOG) {
        win=hwnd;
        for(i=0;i<sizeof(names)/sizeof(names[0]);i++)
            SendDlgItemMessage(win,KIND,LB_ADDSTRING,0,(LPARAM)names[i]);
        SendDlgItemMessage(win,KIND,LB_SETCURSEL,0,0);
        SendDlgItemMessage(win,PC,EM_LIMITTEXT,63,0);
        SendDlgItemMessage(win,PLACE,EM_LIMITTEXT,40,0);
        SendDlgItemMessage(win,NOTE,EM_LIMITTEXT,64,0);
        SendDlgItemMessage(win,LOG,LB_SETHORIZONTALEXTENT,2100,0);
        selectTest();
        return TRUE;
    }
    id=LOWORD(wp);
    if(msg==WM_CLOSE || (msg==WM_COMMAND && id==IDCANCEL)) {
        if(!dirty || confirm("Discard unsaved changes?")) EndDialog(hwnd,0);
        return TRUE;
    }
    if(msg!=WM_COMMAND) return FALSE;
#ifdef __386__
    code=HIWORD(wp);
    (void)lp;
#else
    code=HIWORD(lp);
#endif
    if(id==KIND && code==LBN_SELCHANGE) selectTest();
    else if(id==MANUAL) showActions();
    else if(id==PC && code==EN_CHANGE && SendDlgItemMessage(win,LOG,LB_GETCOUNT,0,0)>0) dirty=1;
    else if(id>=RUN && id<=SKIP) record(id);
#ifdef __386__
    else if(id==USB_BUTTON) DialogBox(GetModuleHandle(NULL),MAKEINTRESOURCE(2),hwnd,usbDialog);
#endif
    else if(id==SAVE) saveReport();
    else if(id==REMOVE) {
        i=(int)SendDlgItemMessage(win,LOG,LB_GETCURSEL,0,0);
        if(i>=0 && confirm("Remove selected result?"))
            dirty=SendDlgItemMessage(win,LOG,LB_DELETESTRING,i,0)>0;
    }
    return TRUE;
}

int PASCAL WinMain(HINSTANCE instance,HINSTANCE previous,LPSTR cmd,int show) {
    int result;
    DLGPROC proc;
    (void)previous;
    (void)cmd;
    (void)show;
#ifdef __386__
    proc=dialog;
#else
    proc=(DLGPROC)MakeProcInstance((FARPROC)dialog,instance);
#endif
    result=DialogBox(instance,MAKEINTRESOURCE(1),NULL,proc);
#ifndef __386__
    FreeProcInstance((FARPROC)proc);
#endif
    return result;
}
