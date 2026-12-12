#ifndef PORTTEST_LPT_H
#define PORTTEST_LPT_H

#include <string.h>
#ifdef __WATCOMC__
#include <conio.h>
#endif

/* SPP registers. Only accept traditional PC parallel-port bases. */
static int lptBase(const char *text) {
    if(*text=='0') text++;
    if(!strcmp(text,"378")) return 0x378;
    if(!strcmp(text,"278")) return 0x278;
    if(!strcmp(text,"3BC") || !strcmp(text,"3bc")) return 0x3bc;
    return 0;
}

typedef struct {
    int matched;
    int mismatch;
    int expected;
    int actual;
} LptResult;

#ifndef LPT_FIXTURE
#if defined(__WATCOMC__) && !defined(__386__)
static int openLpt(void) { return 1; }
static void closeLpt(void) {}
static int readLpt(int address) { return inp(address); }
static void writeLpt(int address,int value) { outp(address,value); }
#else
typedef short (WINAPI *PortRead)(short);
typedef void (WINAPI *PortWrite)(short,short);
typedef BOOL (WINAPI *DriverReady)(void);
static HMODULE ioLibrary;
static PortRead readPort;
static PortWrite writePort;

static void closeLpt(void) {
    if(ioLibrary) FreeLibrary(ioLibrary);
    ioLibrary=NULL;
    readPort=NULL;
    writePort=NULL;
}

static int openLpt(void) {
    char path[MAX_PATH];
    UINT length;
    DriverReady ready;
#ifdef __WATCOMC__
    if(GetVersion()&0x80000000UL) return 1; /* Windows 9x */
#endif
    length=GetSystemDirectoryA(path,MAX_PATH);
    if(!length || length>MAX_PATH-20) return 0;
#ifdef _WIN64
    strcat(path,"\\InpOutx64.dll");
#else
    strcat(path,"\\InpOut32.dll");
#endif
    ioLibrary=LoadLibraryA(path);
    if(!ioLibrary) return 0;
    readPort=(PortRead)(void *)GetProcAddress(ioLibrary,"Inp32");
    writePort=(PortWrite)(void *)GetProcAddress(ioLibrary,"Out32");
    ready=(DriverReady)(void *)GetProcAddress(ioLibrary,"IsInpOutDriverOpen");
    if(readPort && writePort && ready && ready()) return 1;
    closeLpt();
    return 0;
}

static int readLpt(int address) {
#ifdef __WATCOMC__
    if(!readPort) return inp(address);
#endif
    return readPort((short)address)&255;
}

static void writeLpt(int address,int value) {
#ifdef __WATCOMC__
    if(!writePort) {
        outp(address,value);
        return;
    }
#endif
    writePort((short)address,(short)value);
}
#endif
#endif

static int testLpt(int base,LptResult *result) {
    static const int statusBits[]={64,128,32,16,8};
    int data,control,idle,pattern,expected,actual,bit,retry;
    memset(result,0,sizeof(*result));
    data=readLpt(base);
    control=readLpt(base+2);
    if(control==255 && data==255 && readLpt(base+1)==255) return SKIP;
    idle=control&~0x21; /* Forward direction, inactive /STROBE. */
    writeLpt(base+2,idle);
    for(pattern=0;pattern<32;pattern++) {
        expected=128; /* BUSY is inverted in the status register. */
        for(bit=0;bit<5;bit++) {
            if(pattern&(1<<bit)) expected^=statusBits[bit];
        }
        writeLpt(base,pattern);
        readLpt(base+1);
        writeLpt(base+2,idle|1);
        readLpt(base+1);
        writeLpt(base+2,idle);
        for(retry=0;retry<50;retry++) {
            actual=readLpt(base+1)&248;
            if(actual==expected) break;
        }
        if(actual==expected) result->matched++;
        else if(!result->mismatch) {
            result->mismatch=1;
            result->expected=expected;
            result->actual=actual;
        }
    }
    writeLpt(base,data);
    writeLpt(base+2,control);
    return result->matched==32 ? PASS : FAIL;
}
#endif
