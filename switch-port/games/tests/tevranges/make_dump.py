#!/usr/bin/env python3
"""Builds dump_glsl.cpp: sms_gx's own GLSL generator (genVS, genFS, genLineGS of a prepared tree's
ext/sms_gx/src/gx_shader.cpp, Switch variant), cut out by its section markers, plus a main that writes
every program key of a seed file (games/shader-keys-seed*.bin) as GLSL files. The generator is read from
the tree at each run, never copied into this folder, so the test follows the port as it changes.

  make_dump.py TREE OUT.cpp
"""
import re, sys

tree, out = sys.argv[1], sys.argv[2]
src = open(tree + '/ext/sms_gx/src/gx_shader.cpp').read().split('\n')


def find(pattern, start=0):
    for i in range(start, len(src)):
        if re.match(pattern, src[i]): return i
    sys.exit('make_dump.py: %r not found in gx_shader.cpp (the generator moved: update the markers)' % pattern)


def until_closing_brace(i):
    """the lines of the function starting at line i, to its closing '}' at column 0"""
    j = i
    while src[j] != '}': j += 1
    return src[i:j + 1]


parts = []
a = find(r'struct ShaderKey \{'); parts += src[a:find(r'static const uint32_t kShaderKeyLayout', a) + 1]
a = find(r'// -+ vertex shader'); parts += src[a:find(r'// -+ compile / cache', a)]
a = find(r'struct ProgramKey \{'); parts += src[a:find(r'\};', a) + 1]
a = find(r'static const char\* const kLineVaryings'); parts += src[a:find(r'\};', a) + 1]
parts += until_closing_brace(find(r'static std::string genLineVS'))
parts += until_closing_brace(find(r'static std::string genLineGS'))
body = '\n'.join(l for l in parts if 'hashBytes' not in l)   # ProgramKey's operator== only

main = r'''
namespace gx {
State g;
}

int main(int argc, char** argv) {
    using namespace gx;
    if (argc < 3) { fprintf(stderr, "dump_glsl SEED OUTDIR [lines]\n"); return 2; }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    char magic[8]; uint32_t size = 0;
    if (fread(magic, 1, 8, f) != 8 || memcmp(magic, "SMSGXKC1", 8) || fread(&size, 4, 1, f) != 1) {
        fprintf(stderr, "%s: not a key file\n", argv[1]); return 1;
    }
    if (size != sizeof(ProgramKey)) {
        fprintf(stderr, "%s: keys of %u bytes, the generator's are %zu\n", argv[1], size, sizeof(ProgramKey)); return 1;
    }
    ProgramKey key;
    int n = 0;
    bool lines = argc > 3;
    while (fread(&key, sizeof key, 1, f) == 1) {
        memset(&g, 0, sizeof g);
        g.bp[BP_RAS1_SS0] = key.indScale[0];
        g.bp[BP_RAS1_SS1] = key.indScale[1];
        char path[1024];
        std::string vs = lines ? genLineVS(key.k) : genVS(key.k), fs = genFS(key.k);
        snprintf(path, sizeof path, "%s/%05d.vert", argv[2], n);
        FILE* o = fopen(path, "w"); fputs(vs.c_str(), o); fclose(o);
        snprintf(path, sizeof path, "%s/%05d.frag", argv[2], n);
        o = fopen(path, "w"); fputs(fs.c_str(), o); fclose(o);
        if (lines) {
            snprintf(path, sizeof path, "%s/%05d.geom", argv[2], n);
            o = fopen(path, "w"); fputs(genLineGS().c_str(), o); fclose(o);
        }
        n++;
    }
    printf("%d programs\n", n);
    return 0;
}
'''

open(out, 'w').write(
    '// made by make_dump.py from ' + tree + '/ext/sms_gx/src/gx_shader.cpp: do not edit\n'
    '#define __SWITCH__ 1\n#include "gx_internal.h"\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n'
    '#include <string>\nnamespace gx {\n' + body + '\n}\n' + main)
