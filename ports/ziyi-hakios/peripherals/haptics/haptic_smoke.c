/* Target-side only smoke for the existing HakiOS mono signed-16 PCM ABI.
 * It is NOT executed by the host build/test workflow. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int main(void)
{
    int fd=open("/dev/hakios-haptic",O_WRONLY|O_NONBLOCK);
    if(fd<0) { printf("HAPTIC OPEN FAIL errno=%d\n",errno); return 1; }
    int16_t pcm[960]; /* 20ms at 48kHz, peak reported to bounded kernel sequencer */
    for(unsigned i=0;i<960;i++) pcm[i]=(i&32)?24576:-24576;
    ssize_t n=write(fd,pcm,sizeof(pcm));
    if(n!=(ssize_t)sizeof(pcm)) { printf("HAPTIC WRITE FAIL bytes=%ld errno=%d\n",(long)n,errno); close(fd); return 2; }
    usleep(80000); memset(pcm,0,sizeof(pcm));
    n=write(fd,pcm,sizeof(pcm)); close(fd);
    printf("HAPTIC PCM submitted/silence=%ld; inspect hardware log, NOT vibration PASS\n",(long)n);
    return n==(ssize_t)sizeof(pcm)?0:3;
}
