#ifndef ZBL_HOST_MINI_H
#define ZBL_HOST_MINI_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <sys/time.h>
#define O_RDWR 2
int mock_open(const char *,int,...);
int mock_close(int);
int mock_dup2(int,int);
int mock_getpid(void);
int mock_reboot(int);
int mock_gettimeofday(struct timeval *,void *);
int mock_usleep(unsigned);
int mock_printf(const char *,...);
int mock_sysctl(const char *,void *,size_t *,const void *,size_t);
#define open mock_open
#define close mock_close
#define dup2 mock_dup2
#define getpid mock_getpid
#define reboot mock_reboot
#define gettimeofday mock_gettimeofday
#define usleep mock_usleep
#define printf mock_printf
#define sysctlbyname mock_sysctl
#endif
