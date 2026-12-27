// see run.sh
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
struct ProgramKey { uint8_t b[468]; };
#include "keyfile.inc"

#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); exit(1); } } while (0)
static ProgramKey key(int i) { ProgramKey k; memset(&k, i & 255, sizeof k); memcpy(&k, &i, 4); return k; }
static bool holds(const std::vector<ProgramKey>& v, int from, int n) {
    for (int i = 0; i < n; i++) { const ProgramKey k = key(from + i); if (memcmp(&v[size_t(i)], &k, sizeof k)) return false; }
    return true;
}
static long sizeOf(const char* p) { FILE* f = fopen(p, "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); fclose(f); return n; }

int main(int, char** v) {
    const char* p = v[1];
    std::vector<ProgramKey> keep, got;
    for (int i = 0; i < 100; i++) keep.push_back(key(i));
    FILE* f = keysFileReopen(p, keep, 0, false);
    CHECK(f); fclose(f);
    CHECK(keysFileRead(p, got) && got.size() == 100 && holds(got, 0, 100));

    // the game's end stops the process with keys still in the buffer: what is in the file is whole records
    for (int n = 1; n < 80; n += 7) {
        const pid_t c = fork();
        if (!c) {
            FILE* o = fopen(p, "ab");
            keysFileWhole(o);
            for (int i = 0; i < n; i++) { const ProgramKey k = key(1000 + i); fwrite(&k, sizeof k, 1, o); }
            _exit(0);
        }
        waitpid(c, nullptr, 0);
        CHECK((sizeOf(p) - 12) % long(sizeof(ProgramKey)) == 0);
        CHECK(keysFileRead(p, got));
    }

    // a cut record (the lists of before): told, and once written again, what is appended is read back
    f = keysFileReopen(p, keep, 0, false); fclose(f);
    CHECK(!truncate(p, 12 + 99 * 468 + 176));
    CHECK(!keysFileRead(p, got) && got.size() == 99 && holds(got, 0, 99));
    f = keysFileReopen(p, got, got.size(), false);
    const ProgramKey k = key(500);
    fwrite(&k, sizeof k, 1, f); fclose(f);
    CHECK(keysFileRead(p, got) && got.size() == 100 && !memcmp(&got[99], &k, sizeof k));

    // no file, not a key file
    CHECK(!keysFileRead("/nonexistent", got) && got.empty());
    f = fopen(p, "wb"); fputs("something else entirely", f); fclose(f);
    CHECK(!keysFileRead(p, got) && got.empty());
    puts("keyfiles: PASS");
}
