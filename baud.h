#ifndef PORTTEST_BAUD_H
#define PORTTEST_BAUD_H
#include <stdlib.h>
#include <string.h>

/* The Ports profile maps to Windows' saved per-port settings on NT. */
static DWORD savedBaud(const char *name) {
    char key[68],value[160],*end;
    DWORD baud;
    if(strlen(name)>63) return 0;
    strcpy(key,name);
    strcat(key,":");
#if defined(__WATCOMC__) && !defined(__386__)
    GetProfileString("Ports",key,"",value,sizeof(value));
#else
    GetProfileStringA("Ports",key,"",value,sizeof(value));
#endif
    baud=strtoul(value,&end,10);
    if(baud && baud<=100000000UL && (*end==',' || !*end)) return baud;
#if !defined(__WATCOMC__) || defined(__386__)
    {
        COMMCONFIG config;
        DWORD size=sizeof(config);
        memset(&config,0,sizeof(config));
        config.dwSize=size;
        if(GetDefaultCommConfigA(name,&config,&size)) return config.dcb.BaudRate;
        if(size>sizeof(config) && size<=1048576UL) {
            COMMCONFIG *full=calloc(1,size);
            if(!full) return 0;
            full->dwSize=size;
            baud=GetDefaultCommConfigA(name,full,&size) ? full->dcb.BaudRate : 0;
            free(full);
            return baud;
        }
    }
#endif
    return 0;
}

/* 512 bytes at ten bits per byte plus a scheduling margin. */
static DWORD serialTimeout(DWORD baud) {
    return 1500UL+5120000UL/baud;
}
#endif
