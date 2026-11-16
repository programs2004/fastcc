#ifndef MINMAX_H
#define MINMAX_H

#define min(x, y)                                                                                                      \
    ({                                                                                                                 \
        typeof(x) _x = (x);                                                                                            \
        typeof(y) _y = (y);                                                                                            \
        (void)(&_x == &_y);                                                                                            \
        _x < _y ? _x : _y;                                                                                             \
    })

#define max(x, y)                                                                                                      \
    ({                                                                                                                 \
        typeof(x) _x = (x);                                                                                            \
        typeof(y) _y = (y);                                                                                            \
        (void)(&_x == &_y);                                                                                            \
        _x > _y ? _x : _y;                                                                                             \
    })

#define min3(x, y, z) min((typeof(x))min(x, y), z)

#define swap(a, b)                                                                                                     \
    do {                                                                                                               \
        typeof(a) __tmp = (a);                                                                                         \
        (a) = (b);                                                                                                     \
        (b) = __tmp;                                                                                                   \
    } while (0)

#endif
