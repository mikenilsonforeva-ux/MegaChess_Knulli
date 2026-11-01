/* checks every lesson page: FEN loads, demo moves are legal, mate pages end in mate, text fits the layout */
#include "../megachess.h"
#include "../rg35/lessons.h"
#include <stdio.h>
#include <string.h>
int main(void)
{
    int l, i, bad = 0;
    for (l = 0; l < 6; l++) for (i = 0; i < lessons[l].n; i++) {
        const Page *p = &lessons[l].p[i];
        const char *d = p->demo;
        int k = 0;
        init_engine(1);
        if (!mc_set_fen(p->fen)) { printf("L%d P%d bad fen\n", l, i); bad++; continue; }
        while (*d) {
            int f, t, pr = 0, r;
            while (*d == ' ') d++;
            if (!*d) break;
            f = (d[0] - 'a') + 8 * (d[1] - '1'); t = (d[2] - 'a') + 8 * (d[3] - '1');
            d += 4;
            if (*d == 'q') { pr = MC_QUEEN; d++; }
            r = make_move(f, t, pr);
            if (r != MC_OK) { printf("L%d P%d demo move %d illegal\n", l, i, k); bad++; break; }
            k++;
        }
        if (p->mate && game_status() != MC_ST_MATE) { printf("L%d P%d not mate\n", l, i); bad++; }
        if (p->show[0]) {
            int sq = (p->show[0] - 'a') + 8 * (p->show[1] - '1');
            mc_set_fen(p->fen);
            if (!get_piece(sq)) { printf("L%d P%d show square empty\n", l, i); bad++; }
        }
        if (strlen(p->text[0]) > 330 || strlen(p->text[1]) > 480) printf("L%d P%d long text %zu/%zu\n", l, i, strlen(p->text[0]), strlen(p->text[1]));
    }
    printf(bad ? "%d PROBLEMS\n" : "lessons OK\n", bad);
    return bad != 0;
}
