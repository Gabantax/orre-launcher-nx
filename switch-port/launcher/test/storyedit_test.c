/* storyedit-test.sh's C side: each version of versions.txt (after a save and a load, as the Switch keeps them) compiled
 * for every choice of later generations in data.txt, and each version's summary */
#include "../src/host/storyedit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char** argv)
{
    if (argc < 3) { fprintf(stderr, "usage: storyedit_test <game dir> <out dir>\n"); return 2; }
    char p[512], why[300];
    SeData d;
    snprintf(p, sizeof p, "%s/data.txt", argv[1]);
    if (!se_load(&d, p, why, sizeof why)) { fprintf(stderr, "%s\n", why); return 1; }
    SeStore s, s2;
    snprintf(p, sizeof p, "%s/versions.txt", argv[1]);
    if (!se_store_load(&d, &s, p)) { fprintf(stderr, "no versions\n"); return 1; }
    snprintf(p, sizeof p, "%s/versions-saved.txt", argv[2]);
    if (!se_store_save(&d, &s, p) || !se_store_load(&d, &s2, p)) { fprintf(stderr, "save/load failed\n"); return 1; }
    if (s2.n != s.n || strcmp(s2.active, s.active)) { fprintf(stderr, "the saved store differs\n"); return 1; }
    /* "odd" (storyedit-test.js): made here with the editor's calls */
    SeVersion* odd = se_version_new(&d, "Odd");
    for (int t = 0; odd && t < d.ntrainers; t++) {
        int k = -1, isodd = 0;
        for (int j = 0; j < SE_TEAM; j++) {
            const SeMember* m = &d.trainers[t].team[j];
            if (!m->species || m->shadow) continue;
            int bad = m->item == -1;
            for (int q = 0; q < 4; q++) bad |= m->moves[q] == -1;
            if (bad) isodd = 1; else if (k < 0) k = j;
        }
        if (!isodd || k < 0) continue;
        SeMember* m = se_member_to_change(&d, odd, t, k);
        m->level = (int16_t)(m->level % 100 + 1);
    }
    int files = 0;
    for (int c = 0; c < d.nchoices; c++) {
        SeAvail a;
        const SeChoice* ch = &d.choices[c];
        if (!se_avail(&d, &a, ch->rules, ch->gens[0], ch->gens[1], ch->gens[2])) { fprintf(stderr, "no choice\n"); return 1; }
        {
            char* text = se_compile(&d, odd, &a, NULL);
            snprintf(p, sizeof p, "%s/odd-%d%d%d%d.txt", argv[2], ch->rules, ch->gens[0], ch->gens[1], ch->gens[2]);
            FILE* f = fopen(p, "w");
            if (!f || !text) return 1;
            fputs(text, f);
            fclose(f);
            free(text);
        }
        for (int i = 0; i < s2.n; i++) {
            int changes = 0;
            char* text = se_compile(&d, s2.v[i], &a, &changes);
            if (!text) return 1;
            snprintf(p, sizeof p, "%s/%d-%d%d%d%d.txt", argv[2], i, ch->rules, ch->gens[0], ch->gens[1], ch->gens[2]);
            FILE* f = fopen(p, "w");
            if (!f) return 1;
            fputs(text, f);
            fclose(f);
            free(text);
            files++;
        }
        se_avail_free(&a);
    }
    snprintf(p, sizeof p, "%s/summary.txt", argv[2]);
    FILE* f = fopen(p, "w");
    for (int i = 0; f && i < s2.n; i++) { SeSummary m = se_summarize(&d, s2.v[i]); fprintf(f, "%d %d %d %d\n", m.trainers, m.shadows, m.shops, m.prices); }
    if (f) fclose(f);
    printf("%s: %d versions, %d files\n", d.game, s2.n, files);
    se_version_free(odd); se_store_free(&s); se_store_free(&s2); se_free(&d);
    return 0;
}
