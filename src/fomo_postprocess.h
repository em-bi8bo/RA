/***********************************************************************************************************************
 * FOMO 后处理: 把模型输出的 32x32x9 热力图解码成"每类元件数量"
 *
 * 模型输出: uint8 [32][32][9]  (NHWC, 通道0=背景, 通道1..8=8类元件)
 *   元素 (y,x,c) 偏移 = (y*GRID + x)*NUM_CH + c
 *
 * 解码:
 *   1) 逐格对9通道取 argmax; 若最大是背景通道 或 置信度低于阈值 -> 该格判为背景
 *      否则该格标记为 (argmax-1) 类
 *   2) 类无关连通块(4邻接): 把所有前景格连通分块, 每块=一个物体;
 *      块内类别用多数投票确定 -> 吸收物体内部类别抖动, 避免一个物体被切成多个计数
 *      (与PC validate.py一致)
 **********************************************************************************************************************/
#ifndef FOMO_POSTPROCESS_H
#define FOMO_POSTPROCESS_H

#include <stdint.h>

#define FOMO_GRID        32
#define FOMO_NUM_CLASSES 8
#define FOMO_NUM_CH      9   /* 背景 + 8类 */

/* 8类元件名 (与训练 classes.txt 顺序一致) */
extern const char * const fomo_class_names[FOMO_NUM_CLASSES];

/* 单个检测到的物体(一个连通块 = 一个物体) */
#define FOMO_MAX_OBJECTS 64
typedef struct
{
    int8_t  cls;        /* 类别 0..7 (块内多数投票) */
    uint8_t gx0, gy0;   /* 网格bbox左上 (含) */
    uint8_t gx1, gy1;   /* 网格bbox右下 (含) */
} fomo_object_t;

/* 解码结果 */
typedef struct
{
    int counts[FOMO_NUM_CLASSES];   /* 每类元件数量 */
    int total;                       /* 元件总数 */
    /* 每个前景格的类标签(0..7), 背景格为 -1; 供调试用 */
    int8_t label_grid[FOMO_GRID][FOMO_GRID];
    /* 每个物体的网格bbox+类别, 供LCD画框用 (个数=num_objects, 上限FOMO_MAX_OBJECTS) */
    fomo_object_t objects[FOMO_MAX_OBJECTS];
    int num_objects;
} fomo_result_t;

/* 解码: out = 模型输出指针(9216字节), thresh = 前景置信度阈值(uint8, 0-255)
 * 典型阈值 128 (对应概率0.5). 结果写入 res. */
void fomo_decode(const uint8_t *out, uint8_t thresh, fomo_result_t *res);

#endif /* FOMO_POSTPROCESS_H */
