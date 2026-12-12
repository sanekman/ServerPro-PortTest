#ifdef PORT_MODERN
#define _WIN32_WINNT 0x0602
#define DISK_BYTES (4*1024*1024)
#define DISK_SIZE L"4 МиБ"
#else
#define _WIN32_WINNT 0x0501
#define DISK_BYTES 65536
#define DISK_SIZE L"64 КиБ"
#endif
#define UNICODE
#include <windows.h>
#include <commdlg.h>
#ifdef PORT_MODERN
#include <commctrl.h>
#include <winioctl.h>
#endif
#include <stdio.h>
#include <wchar.h>
#include <wctype.h>
#include <stdlib.h>

enum { PC=100, TYPE, DEVICE, LOCATION, HELP_TEXT, NOTE, RUN, PASS, FAIL, SKIP, LOG, DELETE_ROW, REPORT };
#include "lpt.h"
#include "baud.h"
#include "usbports.h"
enum { SERIAL, USB, PARALLEL, KEYBOARD, MOUSE, NETWORK, VIDEO, AUDIO, MIC, OTHER };
static const WCHAR *types[] = {L"COM", L"USB", L"LPT", L"PS/2 клавиатура", L"PS/2 мышь",
    L"Ethernet", L"VGA / DVI / HDMI", L"Аудиовыход", L"Микрофон", L"Другой"};
static const WCHAR *tips[] = {
 L"Выберите COM-порт. Отключите оборудование и установите заглушку TX–RX. Тест сравнит 512 байт на скорости из настроек Windows, 8N1.",
 L"Подключите флешку, выберите букву диска или введите её вручную. Тест создаст временный файл " DISK_SIZE L", прочитает, сравнит и удалит его.",
 L"Выберите базовый адрес LPT (HEX) по ресурсам порта. Подключите заглушку PortTest DB-25M. Проверяются 32 комбинации D0–D4.",
 L"Подключайте PS/2 при выключенном ПК. Введите «Тест 12345» в примечании. Отметьте результат.",
 L"Подключайте PS/2 при выключенном ПК. Проверьте перемещение, обе кнопки и колесо мыши в Windows. Отметьте результат.",
 L"Подключите сетевой кабель. Проверьте скорость в состоянии подключения и передачу файла по этому интерфейсу. Запишите результат.",
 L"Подключите монитор, укажите тип выхода. Проверьте изображение в штатном разрешении и запишите результат.",
 L"Подключите наушники. Включите проверку звука Windows, проверьте оба канала.",
 L"Подключите микрофон. Запишите и воспроизведите речь через программу звукозаписи.",
 L"Укажите название разъёма, опишите выполненную проверку в примечании и отметьте результат."
};
static HWND window;
static int kind=-1;
static BOOL dirty;
static WCHAR device[64];

static void message(const WCHAR *s) {
    MessageBoxW(window,s,L"Диагностика портов",MB_OK | MB_ICONINFORMATION);
}

static BOOL externalDrive(const WCHAR *root) {
    UINT type=GetDriveTypeW(root);
    if(type==DRIVE_REMOVABLE) return TRUE;
#ifdef PORT_MODERN
    if(type==DRIVE_FIXED) {
        WCHAR path[]=L"\\\\.\\X:";
        path[4]=root[0];
        HANDLE volume=CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
        if(volume==INVALID_HANDLE_VALUE) return FALSE;
        STORAGE_PROPERTY_QUERY query={0};
        query.PropertyId=StorageDeviceProperty;
        query.QueryType=PropertyStandardQuery;
        STORAGE_DEVICE_DESCRIPTOR descriptor={0};
        DWORD bytes=0;
        BOOL ok=DeviceIoControl(volume,IOCTL_STORAGE_QUERY_PROPERTY,&query,sizeof(query),
                                &descriptor,sizeof(descriptor),&bytes,NULL);
        CloseHandle(volume);
        return ok && bytes>=sizeof(descriptor) && descriptor.BusType==BusTypeUsb;
    }
#endif
    return FALSE;
}

enum { PC_LABEL=130, TEST_LABEL, TITLE, DEVICE_LABEL, NOTE_LABEL, MANUAL, JOURNAL, DETAILS, PRINT_HINT };
static HFONT heading;
static const WCHAR *testNames[] = {
    L"COM · последовательный порт", L"USB · запись и чтение", L"LPT · эмуляция печати",
    L"PS/2 · клавиатура", L"PS/2 · мышь", L"Сетевой порт Ethernet", L"Видеовыход",
    L"Аудиовыход", L"Микрофонный вход", L"Другой разъём"
};

static void updateMode(void) {
    BOOL manual=kind>PARALLEL || IsDlgButtonChecked(window,MANUAL)==BST_CHECKED;
    ShowWindow(GetDlgItem(window,MANUAL),kind>PARALLEL ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(window,RUN),manual ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(window,PASS),manual ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(window,FAIL),manual ? SW_SHOW : SW_HIDE);
    SetDlgItemTextW(window,NOTE_LABEL,manual ? L"Что проверили и что наблюдали (обязательно)" : L"Примечание (необязательно)");
}

static void updateLog(void) {
    int count=SendDlgItemMessageW(window,LOG,LB_GETCOUNT,0,0);
    int row=SendDlgItemMessageW(window,LOG,LB_GETCURSEL,0,0);
    WCHAR summary[96],text[1100]=L"Здесь появятся подробности выбранной проверки.";
    swprintf(summary,96,L"Журнал проверок   ·   %d",count);
    SetDlgItemTextW(window,JOURNAL,summary);
    if(row>=0) SendDlgItemMessageW(window,LOG,LB_GETTEXT,row,(LPARAM)text);
    SetDlgItemTextW(window,DETAILS,text);
    EnableWindow(GetDlgItem(window,DELETE_ROW),row>=0);
    EnableWindow(GetDlgItem(window,REPORT),count>0);
}

static void selectType(void) {
    int selected=SendDlgItemMessageW(window,TYPE,LB_GETCURSEL,0,0);
    if(selected<0 || selected==kind) return;
    kind=selected;
    SetDlgItemTextW(window,TITLE,testNames[kind]);
    const WCHAR *labels[]={L"Порт (COM1)",L"Диск (E:)",L"Адрес LPT (HEX)"};
    SetDlgItemTextW(window,DEVICE_LABEL,kind<=PARALLEL ? labels[kind] : L"Имя разъёма");
    CheckDlgButton(window,MANUAL,BST_UNCHECKED);
    updateMode();
    SetDlgItemTextW(window,HELP_TEXT,tips[kind]);
    SetDlgItemTextW(window,LOCATION,L"");
    SetDlgItemTextW(window,NOTE,L"");
    SendDlgItemMessageW(window,DEVICE,CB_RESETCONTENT,0,0);

    SetDlgItemTextW(window,RUN,kind==PARALLEL ? L"Эмуляция печати" : kind==USB ? L"Проверить диск" : L"Проверить COM");
    if(kind==PARALLEL) {
        SendDlgItemMessageW(window,DEVICE,CB_ADDSTRING,0,(LPARAM)L"0378");
        SendDlgItemMessageW(window,DEVICE,CB_ADDSTRING,0,(LPARAM)L"0278");
        SendDlgItemMessageW(window,DEVICE,CB_ADDSTRING,0,(LPARAM)L"03BC");
        return;
    }
    if(kind==SERIAL || kind==USB) {
        for(int i=1;i<=(kind==USB ? 26 : 256);i++) {
            WCHAR name[20], target[512];
            if(kind==USB) {
                swprintf(name,20,L"%lc:\\",L'A'+i-1);
                if(!externalDrive(name)) continue;
                name[2]=0;
            } else {
                swprintf(name,20,L"%ls%d",types[kind],i);
                if(!QueryDosDeviceW(name,target,512)) continue;
            }
            SendDlgItemMessageW(window,DEVICE,CB_ADDSTRING,0,(LPARAM)name);
        }
        int choices=SendDlgItemMessageW(window,DEVICE,CB_GETCOUNT,0,0);
        if(!choices && kind==SERIAL)
            SetDlgItemTextW(window,HELP_TEXT,L"COM-порты не обнаружены. Подключите адаптер с заглушкой TX–RX и введите номер порта вручную, например COM3.");
        if(choices==1)
            SendDlgItemMessageW(window,DEVICE,CB_SETCURSEL,0,0);
    }
}

static void formatRate(WCHAR *text, unsigned count, LARGE_INTEGER start, LARGE_INTEGER end) {
    LARGE_INTEGER frequency;
    if(end.QuadPart<=start.QuadPart || !QueryPerformanceFrequency(&frequency)) {
        wcscpy(text,L"нет замера");
        return;
    }
    double seconds=(double)(end.QuadPart-start.QuadPart)/frequency.QuadPart;
    swprintf(text,48,L"%.1f",count/seconds);
}

static int serialTest(WCHAR *detail,DWORD baud) {
    WCHAR path[80];
    swprintf(path,80,L"\\\\.\\%ls",device);
    HANDLE port=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);
    if(port==INVALID_HANDLE_VALUE) {
        swprintf(detail,256,L"Не удалось открыть порт (код %lu)",GetLastError());
        return SKIP;
    }
    DCB settings={0};
    settings.DCBlength=sizeof(settings);
    settings.BaudRate=baud;
    settings.ByteSize=8;
    settings.fBinary=TRUE;
    COMMTIMEOUTS limits={0,0,serialTimeout(baud),0,serialTimeout(baud)};
    DCB original={0},actual={0};
    original.DCBlength=actual.DCBlength=sizeof(DCB);
    BYTE sent[512],received[512];
    for(int i=0;i<512;i++) sent[i]=(BYTE)(GetTickCount()+i*73);
    LARGE_INTEGER start={0},end={0};
    DWORD written=0,read=0;
    int result=SKIP;
    BOOL configured=GetCommState(port,&original) && SetCommState(port,&settings);
    if(!configured || !GetCommState(port,&actual) || !SetCommTimeouts(port,&limits) ||
       !PurgeComm(port,PURGE_RXCLEAR|PURGE_TXCLEAR)) {
        swprintf(detail,256,L"Ошибка настройки (код %lu)",GetLastError());
    } else if(actual.BaudRate!=baud) {
        swprintf(detail,256,L"Драйвер установил %lu бит/с, тест пропущен",actual.BaudRate);
    } else {
        QueryPerformanceCounter(&start);
        BOOL ok=WriteFile(port,sent,sizeof sent,&written,NULL) && written==sizeof sent &&
                ReadFile(port,received,sizeof received,&read,NULL) && read==sizeof received;
        QueryPerformanceCounter(&end);
        if(ok && !memcmp(sent,received,sizeof sent)) {
            WCHAR rate[48];
            formatRate(rate,sizeof sent,start,end);
            swprintf(detail,256,L"TX–RX %lu бит/с 8N1, 512 байт, скорость %ls Б/с",actual.BaudRate,rate);
            result=PASS;
        } else {
            swprintf(detail,256,L"TX–RX %lu бит/с 8N1, отправлено %lu, принято %lu, проверка не пройдена",actual.BaudRate,written,read);
            result=FAIL;
        }
    }
    if(configured && !SetCommState(port,&original)) wcscat(detail,L". Не удалось восстановить параметры COM");
    CloseHandle(port);
    return result;
}

static int diskTest(WCHAR *detail) {
    WCHAR root[]={device[0],L':',L'\\',0},path[MAX_PATH];
    UINT type=GetDriveTypeW(root);
    if((type!=DRIVE_REMOVABLE && type!=DRIVE_FIXED) || !GetTempFileNameW(root,L"PDT",0,path)) {
        wcscpy(detail,L"Проверьте доступность диска и разрешение записи");
        return SKIP;
    }
    static BYTE sent[DISK_BYTES],received[DISK_BYTES];
    srand(GetTickCount());
    for(size_t i=0;i<sizeof sent;i++) sent[i]=(BYTE)rand();
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,NULL,OPEN_EXISTING,FILE_FLAG_WRITE_THROUGH,NULL);
    DWORD count=0;
    int result=SKIP;
    wcscpy(detail,L"Не удалось открыть временный файл");
    if(file!=INVALID_HANDLE_VALUE) {
        LARGE_INTEGER start={0},written={0},reading={0},end={0};
        QueryPerformanceCounter(&start);
        BOOL ok=WriteFile(file,sent,sizeof sent,&count,NULL) && count==sizeof sent && FlushFileBuffers(file);
        QueryPerformanceCounter(&written);
        CloseHandle(file);
        if(ok) {
            file=CreateFileW(path,GENERIC_READ,0,NULL,OPEN_EXISTING,0,NULL);
            QueryPerformanceCounter(&reading);
            ok=file!=INVALID_HANDLE_VALUE && ReadFile(file,received,sizeof received,&count,NULL)
                && count==sizeof received;
            QueryPerformanceCounter(&end);
            ok=ok && !memcmp(sent,received,sizeof sent);
            if(file!=INVALID_HANDLE_VALUE) CloseHandle(file);
        }
        result=ok ? PASS : FAIL;
        if(ok) {
            WCHAR writeRate[48],readRate[48];
            formatRate(writeRate,sizeof sent/1024,start,written);
            formatRate(readRate,sizeof received/1024,reading,end);
            swprintf(detail,256,DISK_SIZE L", данные совпали. Запись %ls КиБ/с, чтение %ls КиБ/с (возможен кэш)",writeRate,readRate);
        } else wcscpy(detail,L"Ошибка записи, чтения или сравнения " DISK_SIZE);
    }
    if(!DeleteFileW(path)) {
        wcscat(detail,L". Не удалось удалить ");
        wcscat(detail,path);
    }
    return result;
}

static void record(int action) {
    WCHAR location[96],note[256],detail[512]=L"Вручную",line[1100];
    GetDlgItemTextW(window,DEVICE,device,64);
    GetDlgItemTextW(window,LOCATION,location,96);
    GetDlgItemTextW(window,NOTE,note,256);
    if(!*device && !*location && (kind==OTHER || action==RUN)) {
        message(L"Укажите порт, диск или расположение разъёма.");
        return;
    }
    if(action==RUN && kind==PARALLEL) {
        char address[64];
        GetDlgItemTextA(window,DEVICE,address,sizeof(address));
        int base=lptBase(address);
        if(!base) {
            message(L"Укажите начальный адрес ввода-вывода LPT из списка.");
            return;
        }
        swprintf(line,1100,L"LPT %04Xh. Порт свободен и подключена только заглушка PortTest? Передать 32 байта?",base);
        if(MessageBoxW(window,line,L"Эмуляция печати",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
        if(!openLpt()) {
            action=SKIP;
            wcscpy(detail,L"Эмуляция печати — нет доступа к LPT через InpOut. См. инструкцию.");
        } else {
            LptResult result;
            action=testLpt(base,&result);
            closeLpt();
            if(action==SKIP) wcscpy(detail,L"Нет ответа от регистров LPT");
            else swprintf(detail,256,L"Эмуляция печати D0–D4, совпало %d/32",result.matched);
            if(action==FAIL) swprintf(detail+wcslen(detail),128,L". Первый сбой, ожидалось %02Xh, получено %02Xh",result.expected,result.actual);
        }
        message(detail);
    } else if(action==RUN) {
        DWORD saved=0;
        if(kind==SERIAL) {
            if(wcsnicmp(device,L"COM",3) || !device[3] || wcsspn(device+3,L"0123456789")!=wcslen(device+3)) {
                message(L"Выберите порт или введите его имя, например COM1.");
                return;
            }
            char name[64];
            GetDlgItemTextA(window,DEVICE,name,sizeof(name));
            saved=savedBaud(name);
            if(saved) swprintf(line,1100,L"%ls, скорость Windows %lu бит/с. Заглушка TX–RX установлена? Начать тест 8N1?",device,saved);
            else swprintf(line,1100,L"%ls, скорость Windows неизвестна. Проверить с заглушкой TX–RX на 9600 бит/с, 8N1?",device);
        } else {
            device[0]=towupper(device[0]);
            if(device[0]<L'A' || device[0]>L'Z' || (device[1] && wcscmp(device+1,L":") && wcscmp(device+1,L":\\"))) {
                message(L"Введите букву диска, например E:");
                return;
            }
            device[1]=L':';
            device[2]=0;
            swprintf(line,1100,L"%ls — это тестовая флешка в выбранном разъёме? Создать временный файл?",device);
        }
        if(MessageBoxW(window,line,L"Проверка",MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
        if(kind==SERIAL) {
            WCHAR test[384];
            action=serialTest(test,saved ? saved : 9600);
            if(saved) swprintf(detail,512,L"Windows %lu бит/с. %ls",saved,test);
            else swprintf(detail,512,L"Скорость Windows неизвестна. %ls",test);
        } else action=diskTest(detail);
        message(detail);
    } else if(action!=SKIP && !*note) {
        message(L"Укажите в примечании, что проверили вручную.");
        return;
    } else if(action==SKIP) {
        wcscpy(detail,L"Тест пропущен");
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    const WCHAR *status=action==PASS ? L"Пройден" : action==FAIL ? L"Ошибка" : L"Не проверен";
    swprintf(line,1100,L"%ls   |   %ls %ls   %ls   |   %02u.%02u.%04u %02u:%02u   |   %ls   %ls",
        status,types[kind],device,location,now.wDay,now.wMonth,now.wYear,now.wHour,now.wMinute,detail,note);
    LRESULT index=SendDlgItemMessageW(window,LOG,LB_ADDSTRING,0,(LPARAM)line);
    if(index<0) {
        message(L"Не удалось добавить запись.");
        return;
    }
    SendDlgItemMessageW(window,LOG,LB_SETCURSEL,index,0);
    dirty=TRUE;
    updateLog();
    SetDlgItemTextW(window,NOTE,L"");
}

static void htmlText(FILE *out,const WCHAR *value) {
    char bytes[4500];
    if(!WideCharToMultiByte(CP_UTF8,0,value,-1,bytes,sizeof bytes,NULL,NULL)) return;
    for(char *p=bytes;*p;p++) {
        if(*p=='<') fputs("&lt;",out);
        else if(*p=='>') fputs("&gt;",out);
        else if(*p=='&') fputs("&amp;",out);
        else fputc((unsigned char)*p,out);
    }
}

static void report(void) {
    int rows=SendDlgItemMessageW(window,LOG,LB_GETCOUNT,0,0);
    if(!rows) {
        message(L"Добавьте результаты проверок.");
        return;
    }
    WCHAR path[MAX_PATH]=L"Ports.html",line[1100];
    OPENFILENAMEW save={0};
    save.lStructSize=sizeof(save);
    save.hwndOwner=window;
    save.lpstrFile=path;
    save.nMaxFile=MAX_PATH;
    save.lpstrFilter=L"HTML (*.html)\0*.html\0";
    save.lpstrDefExt=L"html";
    save.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if(!GetSaveFileNameW(&save)) return;
    WCHAR *extension=wcsrchr(path,L'.');
    if(!extension || wcsicmp(extension,L".html")) {
        message(L"Сохраните отчёт с расширением .html");
        return;
    }
    FILE *out=_wfopen(path,L"wb");
    if(!out) {
        message(L"Не удалось открыть файл для записи.");
        return;
    }
    fputs("<!doctype html><meta http-equiv='Content-Type' content='text/html;charset=utf-8'>"
          "<title>Диагностика портов</title><style>body{font:11pt Arial;margin:5%;color:#172e44}"
          "p{border-top:1px solid #aaa;padding:10px 0;page-break-inside:avoid;word-wrap:break-word}"
          "@media print{small{display:none}}</style><small>Печать — Ctrl+P</small>"
          "<h1>Диагностика внешних портов</h1><b>Компьютер — ",out);
    GetDlgItemTextW(window,PC,line,1100);
    htmlText(out,line);
    fprintf(out,"</b><h3>Записей в журнале — %d</h3>",rows);
    for(int i=0;i<rows;i++) {
        SendDlgItemMessageW(window,LOG,LB_GETTEXT,i,(LPARAM)line);
        fputs("<p>",out);
        htmlText(out,line);
        fputs("</p>",out);
    }
    fputs("<p>Проверил _______________________ &nbsp; Подпись ______________</p>",out);
    int error=ferror(out);
    if(fclose(out) || error) {
        message(L"Ошибка сохранения отчёта.");
        return;
    }
    dirty=FALSE;
    if((INT_PTR)ShellExecuteW(window,L"open",path,NULL,NULL,SW_SHOW)<=32)
        message(L"Отчёт сохранён. Откройте его в браузере и нажмите Ctrl+P.");
}

static INT_PTR CALLBACK dialog(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {

    if(msg==WM_INITDIALOG) {
        window=hwnd;
        LOGFONTW font={0};
        GetObjectW((HFONT)SendMessageW(hwnd,WM_GETFONT,0,0),sizeof(font),&font);
        font.lfWeight=FW_BOLD;
        heading=CreateFontIndirectW(&font);
        int headers[]={PC_LABEL,TEST_LABEL,TITLE,JOURNAL};
        for(unsigned i=0;i<sizeof headers/sizeof *headers;i++)
            SendDlgItemMessageW(hwnd,headers[i],WM_SETFONT,(WPARAM)heading,TRUE);
        RECT list;
        GetClientRect(GetDlgItem(hwnd,TYPE),&list);
        SendDlgItemMessageW(hwnd,TYPE,LB_SETITEMHEIGHT,0,list.bottom/(sizeof types/sizeof *types));
        WCHAR name[256];
        DWORD size=256;
        if(GetComputerNameW(name,&size)) SetDlgItemTextW(hwnd,PC,name);
        for(size_t i=0;i<sizeof types/sizeof *types;i++)
            SendDlgItemMessageW(hwnd,TYPE,LB_ADDSTRING,0,(LPARAM)types[i]);
        SendDlgItemMessageW(hwnd,TYPE,LB_SETCURSEL,0,0);
        SendDlgItemMessageW(hwnd,DEVICE,CB_LIMITTEXT,63,0);
        SendDlgItemMessageW(hwnd,LOCATION,EM_SETLIMITTEXT,95,0);
        SendDlgItemMessageW(hwnd,NOTE,EM_SETLIMITTEXT,255,0);
        SendDlgItemMessageW(hwnd,PC,EM_SETLIMITTEXT,255,0);
        updateLog();
        selectType();
        return TRUE;
    }
    if(msg==WM_DRAWITEM && wp==TYPE) {
        DRAWITEMSTRUCT *item=(DRAWITEMSTRUCT *)lp;
        if(item->itemID>=sizeof types/sizeof *types) return TRUE;
        BOOL active=(item->itemState&ODS_SELECTED)!=0;
        int background=active ? COLOR_HIGHLIGHT : COLOR_WINDOW;
        FillRect(item->hDC,&item->rcItem,GetSysColorBrush(background));
        SetBkColor(item->hDC,GetSysColor(background));
        SetTextColor(item->hDC,GetSysColor(active ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
        RECT bounds=item->rcItem;
        bounds.left+=8;
        DrawTextW(item->hDC,types[item->itemID],-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        if(item->itemState&ODS_FOCUS) DrawFocusRect(item->hDC,&item->rcItem);
        return TRUE;
    }
    if(msg==WM_CTLCOLORSTATIC && heading && (HFONT)SendMessageW((HWND)lp,WM_GETFONT,0,0)==heading) {
        HBRUSH brush=(HBRUSH)DefWindowProcW(hwnd,msg,wp,lp);
        SetTextColor((HDC)wp,RGB(12,85,125));
        return (INT_PTR)brush;
    }
    if(msg==WM_DESTROY) DeleteObject(heading);
    if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)) {
        if(!dirty || MessageBoxW(hwnd,L"Закрыть без сохранения изменений?",L"Журнал",MB_YESNO|MB_DEFBUTTON2)==IDYES)
            EndDialog(hwnd,0);
        return TRUE;
    }
    if(msg!=WM_COMMAND) return FALSE;
    int id=LOWORD(wp);
    if(id==TYPE && HIWORD(wp)==LBN_SELCHANGE) selectType();
    else if(id==MANUAL) updateMode();
    else if(id==LOG && HIWORD(wp)==LBN_SELCHANGE) updateLog();
    else if(id==PC && HIWORD(wp)==EN_CHANGE && SendDlgItemMessageW(hwnd,LOG,LB_GETCOUNT,0,0)>0) dirty=TRUE;
    else if(id>=RUN && id<=SKIP) record(id);
    else if(id==USB_BUTTON) DialogBoxW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(2),hwnd,usbDialog);
    else if(id==REPORT) report();
    else if(id==DELETE_ROW) {
        int row=SendDlgItemMessageW(hwnd,LOG,LB_GETCURSEL,0,0);
        if(row>=0 && MessageBoxW(hwnd,L"Удалить выбранную запись?",L"Журнал",MB_YESNO)==IDYES) {
            int left=SendDlgItemMessageW(hwnd,LOG,LB_DELETESTRING,row,0);
            dirty=left>0;
            if(left) SendDlgItemMessageW(hwnd,LOG,LB_SETCURSEL,min(row,left-1),0);
            updateLog();
        }
    }
    return TRUE;
}

int WINAPI WinMain(HINSTANCE instance,HINSTANCE previous,LPSTR command,int show) {
    (void)previous;
    (void)command;
    (void)show;
#ifdef PORT_MODERN
    INITCOMMONCONTROLSEX controls={sizeof(controls),ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
#endif
    SetErrorMode(SEM_FAILCRITICALERRORS);
    return DialogBoxParamW(instance,MAKEINTRESOURCEW(1),NULL,dialog,0)==-1;
}
