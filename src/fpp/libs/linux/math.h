#ifndef MATH_H
#define MATH_H

#define __round_mask(x, y) ((typeof(x))((y) - 1))

/**
 * round_up - round up to next specified power of 2
 * @x: the value to round
 * @y: multiple to round up to (must be a power of 2)
 */
#define round_up(x, y) ((((x) - 1) | __round_mask(x, y)) + 1)

/**
 * round_down - round down to next specified power of 2
 * @x: the value to round
 * @y: multiple to round down to (must be a power of 2)
 */
#define round_down(x, y) ((x) & ~__round_mask(x, y))

#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))

/**
 * roundup - round up to the next specified multiple
 * @x: the value to up
 * @y: multiple to round up to
 */
#define roundup(x, y)                                                                                                  \
    ({                                                                                                                 \
        typeof(y) __y = (y);                                                                                           \
        (((x) + (__y - 1)) / __y) * __y;                                                                               \
    })

/**
 * rounddown - round down to next specified multiple
 * @x: the value to round
 * @y: multiple to round down to
 */
#define rounddown(x, y)                                                                                                \
    ({                                                                                                                 \
        typeof(x) __x = (x);                                                                                           \
        __x - (__x % (y));                                                                                             \
    })

#endif
