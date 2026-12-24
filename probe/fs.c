// fs <mount point>: how the kernel describes a volume, the way drives.c asks.
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/param.h>

int main(int argc, char **argv) {
    static struct statfs fs[256];
    int n = getfsstat(fs, sizeof fs, MNT_NOWAIT);
    for (int i = 0; i < n; i++)
        if (argc > 1 && !strcmp(fs[i].f_mntonname, argv[1]))
            printf("  device '%s' type '%s' local=%d dontbrowse=%d total=%llu free=%llu\n", fs[i].f_mntfromname, fs[i].f_fstypename,
                   (fs[i].f_flags & MNT_LOCAL) != 0, (fs[i].f_flags & MNT_DONTBROWSE) != 0,
                   (unsigned long long)fs[i].f_blocks * fs[i].f_bsize, (unsigned long long)fs[i].f_bavail * fs[i].f_bsize);
    return 0;
}
