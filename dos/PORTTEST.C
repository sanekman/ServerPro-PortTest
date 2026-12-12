#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>

enum { PASS, FAIL, SKIP };
static const char *status[]={"PASS","FAIL","SKIP"};
static char answer[80],detail[160],label[32],pc[48],report[13];
static unsigned com[4],lpt[3];
static FILE *logfile;

static int input(const char *prompt) {
    int c;
    printf("%s",prompt);
    fflush(stdout);
    if(!fgets(answer,sizeof(answer),stdin)) {
        answer[0]=0;
        return 0;
    }
    if(!strchr(answer,'\n')) {
        while((c=getchar())!='\n' && c!=EOF) {}
    }
    answer[strcspn(answer,"\r\n")]=0;
    return toupper((unsigned char)answer[0]);
}

static int __far diskError(unsigned device,unsigned code,unsigned __far *header) {
    (void)device;
    (void)code;
    (void)header;
    return _HARDERR_FAIL;
}

/* Read BIOS ticks without clearing the midnight rollover flag. */
static unsigned long ticks(void) {
    volatile unsigned long __far *clockPtr=MK_FP(0x40,0x6c);
    unsigned long t;
    do { t=*clockPtr; } while(t!=*clockPtr);
    return t;
}

static unsigned long elapsed(unsigned long start) {
    unsigned long now=ticks();
    return now>=start ? now-start : 0x1800b0UL-start+now;
}

static int waitUart(unsigned base,int mask) {
    unsigned long start=ticks();
    while(!(inp(base+5)&mask)) {
        if(elapsed(start)>=5) return 0;
    }
    return 1;
}

static int serialTest(unsigned base) {
    int lcr,ier,mcr,low,high,i,byte,flags;
    unsigned long start,duration;
    if(inp(base+5)==255) {
        strcpy(detail,"UART unavailable");
        return SKIP;
    }
    lcr=inp(base+3);
    outp(base+3,3);
    ier=inp(base+1);
    outp(base+1,0);
    mcr=inp(base+4);
    outp(base+4,3); /* DTR and RTS, no internal loopback */
    outp(base+3,0x83);
    low=inp(base);
    high=inp(base+1);
    outp(base,12);
    outp(base+1,0);
    outp(base+3,3);
    for(i=0;i<64 && (inp(base+5)&1);i++) inp(base);
    start=ticks();
    for(i=0;i<1024;i++) {
        byte=(i*37U+23)&255;
        if(!waitUart(base,32)) break;
        outp(base,byte);
        if(!waitUart(base,1)) break;
        flags=inp(base+5);
        if(inp(base)!=byte || (flags&30)) break;
    }
    duration=elapsed(start);
    outp(base+3,0x83);
    outp(base,low);
    outp(base+1,high);
    outp(base+3,lcr&127);
    outp(base+4,mcr);
    outp(base+1,ier);
    outp(base+3,lcr);
    sprintf(detail,"TX-RX 9600 bit/s 8N1, %d/1024 bytes",i);
    if(i==1024 && duration)
        sprintf(detail+strlen(detail),", %lu B/s",1024UL*18206/(1000UL*duration));
    return i==1024 ? PASS : FAIL;
}

static int parallelTest(unsigned base) {
    int data=inp(base),control=inp(base+2),i,j,expected,actual;
    static const int bits[]={64,128,32,16,8};
    outp(base+2,control&~32);
    for(i=0;i<32;i++) {
        outp(base,i);
        expected=128; /* BUSY is inverted */
        for(j=0;j<5;j++) if(i&(1<<j)) expected^=bits[j];
        for(j=0;j<50;j++) {
            actual=inp(base+1)&248;
            if(actual==expected) break;
        }
        if(actual!=expected) break;
    }
    outp(base,data);
    outp(base+2,control);
    if(i==32) {
        strcpy(detail,"D0-D4 to status inputs, 32 patterns OK");
        return PASS;
    }
    sprintf(detail,"D0-D4 pattern %02X, expected %02X, got %02X",i,expected,actual);
    return FAIL;
}

static int diskTest(char letter,char *detail) {
    static unsigned char tx[4096],rx[4096];
    char path[]="X:\\PT0000.TMP";
    int fd=-1,i,ok;
    unsigned writes=0,reads=0;
    unsigned long start,writeMs,readMs;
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
    /* Repeat on the same small file to span several BIOS clock ticks. */
    start=ticks();
    do {
        ok=write(fd,tx,sizeof(tx))==sizeof(tx);
        if(close(fd)!=0) ok=0;
        writes++;
        writeMs=elapsed(start)*55UL;
        if(!ok || writeMs>=300 || writes>=2048) break;
        fd=open(path,O_BINARY|O_WRONLY);
        if(fd<0) ok=0;
    } while(ok);
    start=ticks();
    while(ok) {
        fd=open(path,O_BINARY|O_RDONLY);
        if(fd<0) {
            ok=0;
            break;
        }
        ok=read(fd,rx,sizeof(rx))==sizeof(rx) && !memcmp(tx,rx,sizeof(tx));
        close(fd);
        reads++;
        readMs=elapsed(start)*55UL;
        if(readMs>=300 || reads>=2048) break;
    }
    if(ok) {
        if(writeMs) sprintf(writeRate,"%lu",4000UL*writes/writeMs);
        if(readMs) sprintf(readRate,"%lu",4000UL*reads/readMs);
        sprintf(detail,"4 KiB file, write %s KiB/s, read %s KiB/s (cached?)",writeRate,readRate);
    } else strcpy(detail,"4 KiB file test failed");
    if(remove(path)) {
        strcat(detail,", remove ");
        strcat(detail,path);
    }
    return ok ? PASS : FAIL;
}

static int mouseTest(void) {
    union REGS r;
    int x,y,moved=0,buttons=0;
    unsigned long start;
    void (__interrupt __far *handler)(void)=_dos_getvect(0x33);
    strcpy(detail,"No DOS mouse driver");
    if(!handler || *(unsigned char __far *)handler==0xcf) return SKIP;
    r.x.ax=0;
    int86(0x33,&r,&r);
    if(!r.x.ax) return SKIP;
    puts("Move the mouse and click both buttons within 15 seconds.");
    r.x.ax=3;
    int86(0x33,&r,&r);
    x=r.x.cx;
    y=r.x.dx;
    start=ticks();
    while(elapsed(start)<273) {
        r.x.ax=3;
        int86(0x33,&r,&r);
        buttons|=r.x.bx&3;
        if(x!=r.x.cx || y!=r.x.dx) moved=1;
        if(moved && buttons==3) break;
    }
    sprintf(detail,"INT 33h: movement %d, left %d, right %d",moved,buttons&1,buttons>>1);
    return moved && buttons==3 ? PASS : FAIL;
}

static int startReport(void) {
    int i,fd;
    time_t now=time(NULL);
    for(i=0;i<1000;i++) {
        if(!i) strcpy(report,"REPORT.TXT");
        else sprintf(report,"RPT%03d.TXT",i);
        fd=open(report,O_WRONLY|O_CREAT|O_EXCL|O_TEXT,S_IREAD|S_IWRITE);
        if(fd>=0) {
            logfile=fdopen(fd,"wt");
            if(!logfile) { close(fd); return 0; }
            fprintf(logfile,"PORTTEST DOS - PC diagnostics\nPC: %s\n%s",pc,ctime(&now));
            fprintf(logfile,"BIOS addresses (hex), 0000 = not listed\n");
            for(i=0;i<4;i++) fprintf(logfile,"COM%d %04X  ",i+1,com[i]);
            fputc('\n',logfile);
            for(i=0;i<3;i++) fprintf(logfile,"LPT%d %04X  ",i+1,lpt[i]);
            fprintf(logfile,"\nDisk speeds include DOS caching if enabled.\n\n");
            return fflush(logfile)==0 && !ferror(logfile);
        }
        if(errno!=EEXIST) break;
    }
    return 0;
}

static void showPorts(void) {
    int i;
    puts("BIOS port addresses (hex), 0000 = not listed");
    for(i=0;i<4;i++) printf("COM%d %04X  ",i+1,com[i]);
    puts("");
    for(i=0;i<3;i++) printf("LPT%d %04X  ",i+1,lpt[i]);
    puts("");
}

static int chooseTest(void) {
    static const char shortcuts[]="CLDKNMAQ";
    int choice;
    printf("\n  ServerPro PortTest DOS     |     Report: %s\n",report);
    puts("  -------------------------------------------------------------------");
    puts("  1  [C]  COM port           Serial loopback plug, 9600 bit/s");
    puts("  2  [L]  LPT port           Parallel loopback plug, 5 data lines");
    puts("  3  [D]  Disk or USB        Write and read a temporary file");
    puts("  4  [K]  Keyboard           Type a test sequence");
    puts("  5  [N]  DIN-5 keyboard     Test an AT or XT keyboard");
    puts("  6  [M]  Mouse              Move and click both buttons");
    puts("  7  [A]  Other connector    Record a manual test");
    puts("  8  [Q]  Finish             Save report and return to DOS");
    puts("  -------------------------------------------------------------------");
    do {
        choice=input("  Enter a number or letter, then press Enter: ");
        if(feof(stdin)) return 'Q';
        if(choice>='1' && choice<='8') return shortcuts[choice-'1'];
        if(choice && strchr(shortcuts,choice)) return choice;
        puts("  Choose 1 to 8 or Q to finish.");
    } while(1);
}

int main(void) {
    int i,key,index,result;
    unsigned base;
    time_t now;
    char stamp[16];
    _harderr(diskError);
    for(i=0;i<4;i++) com[i]=*(unsigned __far *)MK_FP(0x40,2*i);
    for(i=0;i<3;i++) lpt[i]=*(unsigned __far *)MK_FP(0x40,8+2*i);
    puts("ServerPro PortTest DOS  |  External port diagnostics");
    showPorts();
    input("Computer name or ID (Enter to skip): ");
    sprintf(pc,"%.46s",answer);
    if(!startReport()) {
        puts("Cannot create report. Run from a writable directory.");
        return 1;
    }
    for(;;) {
        key=chooseTest();
        if(key=='Q') break;
        if(key=='C' || key=='L') {
            showPorts();
            index=input(key=='C' ? "COM number (1-4): " : "LPT number (1-3): ")-'1';
            if(index<0 || index>=(key=='C'?4:3)) continue;
            base=key=='C'?com[index]:lpt[index];
            sprintf(label,"%s%d %04Xh",key=='C'?"COM":"LPT",index+1,base);
            if(!base) {
                strcpy(detail,"No BIOS address");
                result=SKIP;
            } else {
                puts("Disconnect normal equipment. Use only the specified loopback plug.");
                puts(key=='C' ? "RS-232 DE9: 2-3" : "LPT DB25: 2-10 3-11 4-12 5-13 6-15");
                if(input("Plug installed and port idle? (Y/N): ")!='Y') continue;
                result=key=='C'?serialTest(base):parallelTest(base);
            }
        } else if(key=='D') {
            key=input("Drive letter: ");
            if(key<'A'||key>'Z') continue;
            sprintf(label,"Disk %c:",key);
            printf("%s - temporary 4 KiB file. ",label);
            if(input("Run? (Y/N): ")!='Y') continue;
            result=diskTest(key,detail);
        } else if(key=='K' || key=='N') {
            if(key=='N') {
                strcpy(label,"DIN-5 keyboard");
                puts("Use only the DIN-5 keyboard. Connect it with the PC powered off.");
            } else strcpy(label,"Keyboard");
            input("Type 12345 and press Enter: ");
            result=strcmp(answer,"12345")==0 ? PASS : FAIL;
            strcpy(detail,"DOS input sample 12345");
        } else if(key=='M') {
            strcpy(label,"Mouse");
            result=mouseTest();
        } else if(key=='A') {
            if(!input("Connector / location: ")) continue;
            sprintf(label,"%.30s",answer);
            key=input("P pass, F fail, S skip: ");
            if(key!='P' && key!='F' && key!='S') continue;
            result=key=='P'?PASS:key=='F'?FAIL:SKIP;
            strcpy(detail,"Manual test");
        } else continue;
        printf("%s %s - %s\n",status[result],label,detail);
        input("Location / notes / manual speed (Enter to skip): ");
        now=time(NULL);
        strftime(stamp,sizeof(stamp),"%H:%M:%S",localtime(&now));
        fprintf(logfile,"%s  %-4s  %s\n  %s\n",stamp,status[result],label,detail);
        if(*answer) fprintf(logfile,"  %.76s\n",answer);
        if(fflush(logfile) || ferror(logfile)) {
            puts("Report write error.");
            return 1;
        }
    }
    fprintf(logfile,"\nTechnician: __________________   Signature: ________________\n");
    if(ferror(logfile) || fclose(logfile)) {
        puts("Report write error.");
        return 1;
    }
    printf("Saved %s. To print on a text printer: COPY %s PRN\n",report,report);
    return 0;
}
