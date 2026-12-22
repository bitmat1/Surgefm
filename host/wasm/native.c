/* SPDX-License-Identifier: GPL-3.0-or-later */
/* engine.c run natively against test.mjs's lines on stdin (the load's answer, a hash of the sound, its peak, the patch):
 * the same sound, bit for bit? Each patch in a fresh process. */
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "engine.c"

static uint32_t play(const char *p, int *r)
{
    static const int chord[4] = {57, 61, 64, 69};
    FILE *f = fopen(p, "rb");
    size_t n;
    uint32_t h = 2166136261u, v;
    int k, i;
    e_init();
    e_begin();
    while (f && (n = fread(e_chunk(), 1, CHUNK, f)) > 0)
        e_feed((uint32_t)n);
    *r = e_end();
    for (k = 0; !*r && k < 172; k++) {  /* 0.5 s: the chord held 0.35 s */
        if (k == 0 || k == 120)
            for (i = 0; i < 4; i++)
                e_midi(k ? 0x80 : 0x90, chord[i], 100);
        e_render(128);
        for (i = 0; i < 256; i++) {
            float x = i < 128 ? out[0][i] : out[1][i - 128];
            memcpy(&v, &x, 4);
            h = (h ^ v) * 16777619u;
        }
    }
    return h;
}

int main(void)
{
    char line[2048], path[2048];
    int n = 0, plays = 0, bad = 0, r;
    unsigned h;
    float pk;
    while (fgets(line, sizeof line, stdin)) {
        int fd[2], got[2] = {-1, 0};
        pid_t kid;
        if (sscanf(line, "%d %x %f %[^\n]", &r, &h, &pk, path) != 4)
            continue;
        if (pipe(fd) || (kid = fork()) < 0)
            return perror("fork"), 2;
        if (!kid) {
            got[1] = (int)play(path, &got[0]);
            (void)!write(fd[1], got, sizeof got);
            _exit(0);
        }
        close(fd[1]);
        (void)!read(fd[0], got, sizeof got);
        close(fd[0]);
        waitpid(kid, 0, 0);
        n++, plays += r == 0;
        if (got[0] != r || (unsigned)got[1] != h)
            bad++, printf("DIFFERS %s\n", path);
    }
    printf("%d patches, %d play, %d differ\n", n, plays, bad);
    return bad != 0 || !n;
}
