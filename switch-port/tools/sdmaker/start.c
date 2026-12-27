/* The program a player double-clicks on Linux: Electron beside it, without Chromium's own sandbox. That needs a setuid
 * helper owned by root (an unpacked archive has none) or user namespaces (Ubuntu 24.04 forbids them to programs it
 * doesn't know), and without either Electron ends before its window opens. The window shows only the program's own pages. */
#include <libgen.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char** argv) {
    char self[PATH_MAX], file[PATH_MAX + 32];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n < 0) { perror("orre-sd-maker"); return 1; }
    self[n] = 0;
    snprintf(file, sizeof file, "%s/program/orre-sd-maker", dirname(self));
    char** args = calloc((size_t)argc + 2, sizeof *args);
    if (!args) return 1;
    args[0] = file; args[1] = "--no-sandbox";
    for (int i = 1; i < argc; i++) args[i + 1] = argv[i];
    execv(file, args);
    perror(file);
    return 1;
}
