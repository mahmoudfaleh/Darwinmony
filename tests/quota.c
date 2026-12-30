// Run as /system/bin/storage_daemon in a scratch guest root, without starting HarmonyOS.
// Build as a static arm64 Linux executable. The probe only reads quota information.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/quota.h>
#include <sys/statvfs.h>

int main(int argc, char **argv)
{
    const char *data = "/dev/block/by-name/userdata";
    struct statvfs fs;
    if (statvfs("/data", &fs) || !fs.f_blocks) return 1;
    printf("data blocks %llu, available %llu\n", (unsigned long long)fs.f_blocks,
           (unsigned long long)fs.f_bavail);
    struct { struct dqblk q; unsigned long guard; } result;
    memset(&result, 0xff, sizeof result);
    int cmd = QCMD(Q_GETQUOTA, USRQUOTA);
    // With an argument run under a different program name and expect no emulation.
    if (argc > 1) return quotactl(cmd, data, 20001006, (void *)&result.q) == 0;
    if (quotactl(cmd, data, 20001006, (void *)&result.q)) {
        perror("guest uid quota");
        return 2;
    }
    if (result.q.dqb_curspace || result.q.dqb_curinodes || result.q.dqb_valid ||
        result.guard != ~0UL) return 3;
    if (!quotactl(cmd, "/dev/block/other", 20001006, (void *)&result.q)) return 4;
    if (!quotactl(QCMD(Q_GETQUOTA, GRPQUOTA), data, 0, (void *)&result.q)) return 5;
    if (!quotactl(cmd, data, 0, NULL) || errno != EFAULT) return 6;
    puts("guest quota checks passed");
    return 0;
}
