/* GCC/newlib 系统调用适配。串口发送沿用原 fputc 的等待条件和寄存器。
 * 不初始化或改动串口引脚、波特率，不使用半主机接口。
 */
#include "./SYSTEM/usart/usart.h"
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

extern unsigned char __HeapBase, __HeapLimit;
void *_sbrk(ptrdiff_t increment)
{
    static uintptr_t current;
    uintptr_t old, amount;
    if (current == 0U) current = (uintptr_t)&__HeapBase;
    old = current;
    if (increment >= 0) {
        amount = (uintptr_t)increment;
        if (amount > (uintptr_t)&__HeapLimit - old) { errno = ENOMEM; return (void *)-1; }
        current += amount;
    } else {
        amount = (uintptr_t)(-(increment + 1)) + 1U;
        if (amount > old - (uintptr_t)&__HeapBase) { errno = ENOMEM; return (void *)-1; }
        current -= amount;
    }
    return (void *)old;
}
int _write(int fd, const void *buffer, size_t count)
{
    const unsigned char *bytes = buffer;
    size_t i;
    if (fd != 1 && fd != 2) { errno = EBADF; return -1; }
    for (i = 0; i < count; ++i) {
        while ((USART_UX->ISR & 0x40U) == 0U) { }
        USART_UX->TDR = bytes[i];
    }
    return (int)count;
}
int _read(int fd, void *buffer, size_t count)
{ (void)fd; (void)buffer; (void)count; errno = ENOSYS; return -1; }
int _close(int fd) { (void)fd; errno = EBADF; return -1; }
int _fstat(int fd, struct stat *st)
{ if (fd < 0 || fd > 2) { errno = EBADF; return -1; } *st = (struct stat){0}; st->st_mode = S_IFCHR; return 0; }
int _isatty(int fd) { return fd >= 0 && fd <= 2; }
int _lseek(int fd, int offset, int whence)
{ (void)fd; (void)offset; (void)whence; errno = ESPIPE; return -1; }
int _getpid(void) { return 1; }
int _kill(int pid, int sig)
{ (void)pid; (void)sig; errno = EINVAL; return -1; }
void _exit(int status)
{ (void)status; for (;;) { __WFI(); } }

/* 自定义启动入口不链接 crt0，提供 C 运行时空钩子。 */
void _init(void) { }
void _fini(void) { }
