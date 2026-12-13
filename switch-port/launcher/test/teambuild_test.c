/* teambuild-test.sh's C side: the same parties and rooms through teambuild.c, printed as teambuild-test.js prints the
 * launcher's own results. */
#include "../src/host/teambuild.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static void json_string(FILE* f, const char* s)
{
    fputc('"', f);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fprintf(f, "\\%c", *s);
        else if (*s == '\n') fputs("\\n", f);
        else fputc(*s, f);
    }
    fputc('"', f);
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    char path[512], why[300];
    static TbData d;
    snprintf(path, sizeof path, "%s/data.txt", argv[1]);
    if (!tb_load(&d, path, why, sizeof why)) { fprintf(stderr, "%s\n", why); return 1; }
    static TbOnline o;
    snprintf(path, sizeof path, "%s/parties.txt", argv[1]);
    if (!tb_online_load(&o, path)) { fprintf(stderr, "no parties\n"); return 1; }
    snprintf(path, sizeof path, "%s/rooms.txt", argv[1]);
    FILE* rf = fopen(path, "r");
    FILE* out = fopen(argv[2], "w");
    char line[4096];
    for (int i = 0; i < o.n && fgets(line, sizeof line, rf); i++) {
        TbParty* p = &o.parties[i];
        for (int s = 0; s < p->n; s++) {
            const TbSpecies* sp = tb_species(&d, p->gen, p->sets[s].species);
            char w[512]; tb_wire(&p->sets[s], sp ? sp->gender : 255, s, w, sizeof w);
            fprintf(out, "W %d %d %s\n", i, s, w);
        }
        TbRules r; tb_rules_parse(line, &r);
        char t[600];
        fprintf(out, "L %d %s\n", i, tb_rules_line(&r, t, sizeof t) ? t : "-");
        tb_describe(&r, t, sizeof t);
        fprintf(out, "D %d %s\n", i, t);
        char probs[40][160];
        const int np = tb_problems(&d, &r, p, probs, 40);
        for (int k = 0; k < np; k++) fprintf(out, "P %d %s\n", i, probs[k]);
        const char* tab = strchr(line, '\t');
        const int level = tab ? atoi(tab + 1) : 0;
        char* sd = tb_showdown_text(&d, p, level);
        fprintf(out, "S %d ", i); json_string(out, sd); fputc('\n', out);
        static TbParty back;
        char sp_probs[40][160]; int nsp = 0;
        tb_showdown_parse(&d, sd, p->gen, &back, sp_probs, 40, &nsp);
        for (int k = 0; k < back.n; k++) {
            const TbSpecies* spc = tb_species(&d, p->gen, back.sets[k].species);
            char w[512]; tb_wire(&back.sets[k], spc ? spc->gender : 255, 0, w, sizeof w);
            fprintf(out, "R %d %s\n", i, w);
        }
        for (int k = 0; k < nsp; k++) fprintf(out, "Q %d %s\n", i, sp_probs[k]);
        free(sd);
    }
    fclose(out);
    tb_free(&d);
    return 0;
}
