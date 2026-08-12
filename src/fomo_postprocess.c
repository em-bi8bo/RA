/***********************************************************************************************************************
 * FOMO 后处理实现 (见 fomo_postprocess.h 说明)
 **********************************************************************************************************************/
#include "fomo_postprocess.h"
#include <string.h>

const char * const fomo_class_names[FOMO_NUM_CLASSES] =
{
    "Chip resistor",      /* 0 */
    "Diode",              /* 1 */
    "Plug resistor",      /* 2 */
    "Power inductor",     /* 3 */
    "SMD capacitor",      /* 4 */
    "Al elec cap(TH)",    /* 5 缩写: Through-hole aluminum electrolytic capacitor */
    "transistor",         /* 6 */
    "varistor",           /* 7 */
};

/* 取输出 (y,x,c) 元素: NHWC 布局 */
static inline uint8_t out_at(const uint8_t *out, int y, int x, int c)
{
    return out[(y * FOMO_GRID + x) * FOMO_NUM_CH + c];
}

void fomo_decode(const uint8_t *out, uint8_t thresh, fomo_result_t *res)
{
    /* 工作网格: -1=背景, 0..7=前景类标签; flood fill 会把已访问格清成 -2 */
    int8_t work[FOMO_GRID][FOMO_GRID];

    memset(res, 0, sizeof(*res));

    /* 步骤1: 逐格 argmax -> 类标签 (背景或低置信度 -> -1) */
    for (int y = 0; y < FOMO_GRID; y++)
    {
        for (int x = 0; x < FOMO_GRID; x++)
        {
            uint8_t best_v = 0;
            int best_c = 0;
            for (int c = 0; c < FOMO_NUM_CH; c++)
            {
                uint8_t v = out_at(out, y, x, c);
                if (v > best_v)
                {
                    best_v = v;
                    best_c = c;
                }
            }
            int8_t label = (best_c == 0 || best_v < thresh)
                           ? (int8_t)-1 : (int8_t)(best_c - 1);
            res->label_grid[y][x] = label;
            work[y][x] = label;
        }
    }

    /* 步骤2: 类无关连通块(4邻接). 每块=一个物体, 块内多数投票定类.
     * 用显式栈避免递归. (与PC validate.py 的 decode_counts 一致) */
    static int16_t stack[FOMO_GRID * FOMO_GRID];
    static const int dy[4] = { -1, 1, 0, 0 };
    static const int dx[4] = { 0, 0, -1, 1 };

    res->total = 0;
    res->num_objects = 0;

    for (int y = 0; y < FOMO_GRID; y++)
    {
        for (int x = 0; x < FOMO_GRID; x++)
        {
            if (work[y][x] < 0)     /* 背景或已访问 */
                continue;

            /* 新连通块: flood fill, 同时统计 bbox 与各类票数 */
            int votes[FOMO_NUM_CLASSES];
            memset(votes, 0, sizeof(votes));
            uint8_t gx0 = (uint8_t)x, gy0 = (uint8_t)y, gx1 = (uint8_t)x, gy1 = (uint8_t)y;

            int sp = 0;
            stack[sp++] = (int16_t)(y * FOMO_GRID + x);
            votes[work[y][x]]++;
            work[y][x] = -2;        /* 标记已访问 */

            while (sp > 0)
            {
                int16_t idx = stack[--sp];
                int cy = idx / FOMO_GRID;
                int cx = idx % FOMO_GRID;
                if (cx < gx0) gx0 = (uint8_t)cx;
                if (cx > gx1) gx1 = (uint8_t)cx;
                if (cy < gy0) gy0 = (uint8_t)cy;
                if (cy > gy1) gy1 = (uint8_t)cy;

                for (int k = 0; k < 4; k++)
                {
                    int ny = cy + dy[k];
                    int nx = cx + dx[k];
                    if (ny >= 0 && ny < FOMO_GRID && nx >= 0 && nx < FOMO_GRID
                        && work[ny][nx] >= 0)
                    {
                        votes[work[ny][nx]]++;
                        work[ny][nx] = -2;
                        stack[sp++] = (int16_t)(ny * FOMO_GRID + nx);
                    }
                }
            }

            /* 多数投票定类 */
            int best_cls = 0, best_votes = votes[0];
            for (int c = 1; c < FOMO_NUM_CLASSES; c++)
            {
                if (votes[c] > best_votes) { best_votes = votes[c]; best_cls = c; }
            }

            res->counts[best_cls]++;
            res->total++;
            if (res->num_objects < FOMO_MAX_OBJECTS)
            {
                fomo_object_t *o = &res->objects[res->num_objects++];
                o->cls = (int8_t)best_cls;
                o->gx0 = gx0; o->gy0 = gy0; o->gx1 = gx1; o->gy1 = gy1;
            }
        }
    }
}
