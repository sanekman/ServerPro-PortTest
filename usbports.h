#ifndef PORTTEST_USBPORTS_H
#define PORTTEST_USBPORTS_H
#include <stddef.h>
#include <setupapi.h>
#include <winioctl.h>
#include <usbioctl.h>

#ifdef __WATCOMC__
#define USB_TEXT(ru,en) en
#define USB_RESULT BOOL
#else
#define USB_TEXT(ru,en) L##ru
#define USB_RESULT INT_PTR
#endif

enum { USB_BUTTON=120, USB_SUMMARY, USB_LIST, USB_REFRESH };
static const GUID hubInterface={0xf18a0e88,0xc30c,0x11d0,{0x88,0x15,0,0xa0,0xc9,6,0xbe,0xd8}};

typedef struct { int busy,freePorts,storage,unknown; } UsbTotals;

/* USB configuration descriptors can contain multiple interfaces. */
static BOOL storageInterface(const BYTE *data,DWORD size,BYTE active) {
    DWORD offset=0,total;
    if(size<9 || data[0]<9 || data[1]!=2 || data[5]!=active) return FALSE;
    total=data[2]+256U*data[3];
    if(total>size) return FALSE;
    while(offset+2<=total) {
        BYTE length=data[offset];
        if(length<2 || length>total-offset) return FALSE;
        if(data[offset+1]==4 && length>=9 && data[offset+5]==8) return TRUE;
        offset+=length;
    }
    return FALSE;
}

static BOOL isStorage(HANDLE hub,USB_NODE_CONNECTION_INFORMATION *info) {
    unsigned index;
    DWORD bytes,header=offsetof(USB_DESCRIPTOR_REQUEST,Data);
    BYTE buffer[4096];
    USB_DESCRIPTOR_REQUEST *request=(USB_DESCRIPTOR_REQUEST *)buffer;
    if(info->DeviceDescriptor.bDeviceClass==8) return TRUE;
    if(!info->CurrentConfigurationValue) return FALSE;
    for(index=0;index<info->DeviceDescriptor.bNumConfigurations;index++) {
        memset(buffer,0,header);
        request->ConnectionIndex=info->ConnectionIndex;
        request->SetupPacket.bmRequest=0x80;
        request->SetupPacket.bRequest=6;
        request->SetupPacket.wValue=(USHORT)(0x0200+index);
        request->SetupPacket.wLength=(USHORT)(sizeof(buffer)-header);
        if(DeviceIoControl(hub,IOCTL_USB_GET_DESCRIPTOR_FROM_NODE_CONNECTION,
            buffer,sizeof(buffer),buffer,sizeof(buffer),&bytes,NULL) && bytes>header &&
            storageInterface(buffer+header,bytes-header,info->CurrentConfigurationValue)) return TRUE;
    }
    return FALSE;
}

static void scanHub(HWND dlg,int number,const char *path,UsbTotals *totals) {
    HANDLE hub=INVALID_HANDLE_VALUE;
    USB_NODE_INFORMATION node;
    DWORD bytes,port;
    BYTE buffer[2048];
    USB_NODE_CONNECTION_INFORMATION *info=(USB_NODE_CONNECTION_INFORMATION *)buffer;
    TCHAR row[200];
    const TCHAR *label;
    if(path) hub=CreateFileA(path,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                             NULL,OPEN_EXISTING,0,NULL);
    memset(&node,0,sizeof(node));
    if(hub==INVALID_HANDLE_VALUE || !DeviceIoControl(hub,IOCTL_USB_GET_NODE_INFORMATION,
        &node,sizeof(node),&node,sizeof(node),&bytes,NULL) || bytes<6) {
        totals->unknown++;
        wsprintf(row,USB_TEXT("Хаб %d   —   нет доступа","Hub %d   -   unavailable"),number);
        SendDlgItemMessage(dlg,USB_LIST,LB_ADDSTRING,0,(LPARAM)row);
    } else for(port=1;port<=node.u.HubInformation.HubDescriptor.bNumberOfPorts;port++) {
        int prefix=wsprintf(row,USB_TEXT("Хаб %d    Порт %02u     ","Hub %d    Port %02u     "),number,(unsigned)port);
        memset(buffer,0,sizeof(buffer));
        info->ConnectionIndex=port;
        if(!DeviceIoControl(hub,IOCTL_USB_GET_NODE_CONNECTION_INFORMATION,
            buffer,sizeof(buffer),buffer,sizeof(buffer),&bytes,NULL) ||
            bytes<offsetof(USB_NODE_CONNECTION_INFORMATION,PipeList)) {
            totals->unknown++;
            lstrcpy(row+prefix,USB_TEXT("Нет данных","Unavailable"));
        } else if(info->ConnectionStatus==NoDeviceConnected) {
            totals->freePorts++;
            lstrcpy(row+prefix,USB_TEXT("Свободен","Free"));
        } else if(info->ConnectionStatus==DeviceConnected) {
            totals->busy++;
            if(info->DeviceIsHub) label=USB_TEXT("Концентратор","Hub");
            else if(isStorage(hub,info)) {
                label=USB_TEXT("Накопитель","Storage");
                totals->storage++;
            } else label=USB_TEXT("Устройство","Device");
            wsprintf(row+prefix,USB_TEXT("Занят  /  %s     %04X:%04X","In use  /  %s     %04X:%04X"),
                     label,info->DeviceDescriptor.idVendor,info->DeviceDescriptor.idProduct);
        } else {
            totals->unknown++;
            wsprintf(row+prefix,USB_TEXT("Состояние USB %d","USB status %d"),info->ConnectionStatus);
        }
        SendDlgItemMessage(dlg,USB_LIST,LB_ADDSTRING,0,(LPARAM)row);
    }
    if(hub!=INVALID_HANDLE_VALUE) CloseHandle(hub);
}

/* Resolve at run time so Windows releases without USB support can still start. */
static void refreshUsb(HWND dlg) {
    HDEVINFO (WINAPI *getList)(const GUID *,LPCSTR,HWND,DWORD);
    BOOL (WINAPI *enumerate)(HDEVINFO,PSP_DEVINFO_DATA,const GUID *,DWORD,PSP_DEVICE_INTERFACE_DATA);
    BOOL (WINAPI *getPath)(HDEVINFO,PSP_DEVICE_INTERFACE_DATA,PSP_DEVICE_INTERFACE_DETAIL_DATA_A,DWORD,PDWORD,PSP_DEVINFO_DATA);
    BOOL (WINAPI *destroy)(HDEVINFO);
    HMODULE api;
    HDEVINFO list;
    SP_DEVICE_INTERFACE_DATA item;
    BYTE buffer[2048];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_A path=(PSP_DEVICE_INTERFACE_DETAIL_DATA_A)buffer;
    UsbTotals totals={0};
    TCHAR text[180];
    int index=0;
    int top=(int)SendDlgItemMessage(dlg,USB_LIST,LB_GETTOPINDEX,0,0);
    SendDlgItemMessage(dlg,USB_LIST,WM_SETREDRAW,FALSE,0);
    SendDlgItemMessage(dlg,USB_LIST,LB_RESETCONTENT,0,0);
    api=LoadLibraryA("setupapi.dll");
    if(api) {
        getList=(void *)GetProcAddress(api,"SetupDiGetClassDevsA");
        enumerate=(void *)GetProcAddress(api,"SetupDiEnumDeviceInterfaces");
        getPath=(void *)GetProcAddress(api,"SetupDiGetDeviceInterfaceDetailA");
        destroy=(void *)GetProcAddress(api,"SetupDiDestroyDeviceInfoList");
        if(getList && enumerate && getPath && destroy) {
            list=getList(&hubInterface,NULL,NULL,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
            if(list!=INVALID_HANDLE_VALUE) {
                item.cbSize=sizeof(item);
                while(enumerate(list,NULL,&hubInterface,index,&item)) {
                    index++;
                    path->cbSize=sizeof(*path);
                    scanHub(dlg,index,getPath(list,&item,path,sizeof(buffer),NULL,NULL)
                            ?path->DevicePath:NULL,&totals);
                }
                destroy(list);
            }
        }
        FreeLibrary(api);
    }
    if(index) wsprintf(text,USB_TEXT("Занято %d    Накопителей %d    Свободно %d    Нет данных %d",
        "In use %d    Storage %d    Free %d    Unknown %d"),totals.busy,totals.storage,totals.freePorts,totals.unknown);
    else lstrcpy(text,USB_TEXT("Windows не предоставила данные о USB-концентраторах.",
                               "No USB hub information available from Windows."));
    SetDlgItemText(dlg,USB_SUMMARY,text);
    SendDlgItemMessage(dlg,USB_LIST,LB_SETTOPINDEX,top,0);
    SendDlgItemMessage(dlg,USB_LIST,WM_SETREDRAW,TRUE,0);
    InvalidateRect(GetDlgItem(dlg,USB_LIST),NULL,TRUE);
}

static USB_RESULT CALLBACK usbDialog(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) {
    (void)lp;
    if(msg==WM_INITDIALOG || (msg==WM_COMMAND && LOWORD(wp)==USB_REFRESH)) {
        refreshUsb(dlg);
        return TRUE;
    }
    if(msg==WM_DEVICECHANGE) SetTimer(dlg,1,700,NULL);
    if(msg==WM_TIMER && wp==1) {
        KillTimer(dlg,1);
        refreshUsb(dlg);
        return TRUE;
    }
    if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)) {
        EndDialog(dlg,0);
        return TRUE;
    }
    return FALSE;
}
#endif
