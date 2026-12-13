/* storyparty-test.sh's C side: the Story party of a card save through teambuild.c, printed as storyparty-test.js prints
 * the launcher's own (story-party.js readStoryParty, wireMember, wireVariants; crossplay.js storyMembers under Colosseum's
 * rules, which need nothing from the disc). */
#include "../src/host/teambuild.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    static TbStory s;
    static TbData d;   /* (empty: the names aren't compared) */
    char why[200] = "";
    const int r = tb_story_read(argv[1], !strcmp(argv[2], "xd"), &s, why, sizeof why);
    printf("R %d %d %d %d\n", r, s.n, s.left_out, s.packs_left_out);
    for (int i = 0; i < s.n; i++) printf("W %d %d %d %s\n", i, s.level[i], s.variant[i], s.wire[i]);
    TbRules rules; memset(&rules, 0, sizeof rules); rules.rules = 3; rules.size = 3;
    int keep[TB_PARTY], nwhy = 0; char lines[TB_PARTY][160];
    tb_story_cross(&d, &rules, &s, keep, lines, TB_PARTY, &nwhy);
    for (int i = 0; i < s.n; i++) printf("K %d %d\n", i, keep[i]);
    return 0;
}
