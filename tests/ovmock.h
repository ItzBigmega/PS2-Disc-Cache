/* Host stand-ins for the PSL1GHT headers and the VSH imports used by overlay/overlay.c
 * (included through -DHOST_TEST). The functions are defined in tests/test_overlay.c. */
#ifndef OVMOCK_H
#define OVMOCK_H
#include <stdint.h>
#include <stddef.h>
#include <sys/stat.h>
typedef uint8_t u8;typedef uint16_t u16;typedef uint32_t u32;typedef uint64_t u64;typedef int32_t s32;typedef int64_t s64;
typedef struct {void *func,*rtoc;u64 zero;} opd64;typedef struct {u32 func,rtoc;} opd32;
typedef struct stat sysFSStat;
#define SYS_O_RDONLY 0
#define SYS_O_WRONLY 1
#define SYS_O_CREAT 0100
#define SYS_O_APPEND 02000
s64 mock_call(u64,u64,u64,u64,u64,u64,u64,u64);
#define lv2syscall0(n) s64 p1 __attribute__((unused))=mock_call(n,0,0,0,0,0,0,0)
#define lv2syscall1(n,a) s64 p1 __attribute__((unused))=mock_call(n,(u64)(a),0,0,0,0,0,0)
#define lv2syscall2(n,a,b) s64 p1 __attribute__((unused))=mock_call(n,(u64)(a),(u64)(b),0,0,0,0,0)
#define lv2syscall3(n,a,b,c) s64 p1 __attribute__((unused))=mock_call(n,(u64)(a),(u64)(b),(u64)(c),0,0,0,0)
#define lv2syscall4(n,a,b,c,d) s64 p1 __attribute__((unused))=mock_call(n,(u64)(a),(u64)(b),(u64)(c),(u64)(d),0,0,0)
#define lv2syscall6(n,a,b,c,d,e,f) s64 p1 __attribute__((unused))=mock_call(n,(u64)(a),(u64)(b),(u64)(c),(u64)(d),(u64)(e),(u64)(f),0)
int sysLv2FsOpen(const char*,int,s32*,u32,const void*,u64);
int sysLv2FsRead(s32,void*,u64,u64*);
int sysLv2FsWrite(s32,const void*,u64,u64*);
int sysLv2FsClose(s32);
int sysLv2FsLSeek64(s32,u64,s32,u64*);
int sysLv2FsStat(const char*,sysFSStat*);
int sysLv2FsUnlink(const char*);
int sysLv2FsMkdir(const char*,s32);
int sysThreadJoin(u64,u64*);
#endif
