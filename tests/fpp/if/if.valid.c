// RUN: %cpp %s

#if 0 && (0, 1)
#endif

#if 1 || (0, 1)
#endif

#if 0 ? (0, 1) : 1
#endif

#if 1 ? 1 : (0, 1)
#endif

#if 0 && (1 / 0)
#endif

#if 1 || (1 / 0)
#endif

#if 0 ? (1 / 0) : 1
#endif

#if 1 ? 1 : (1 / 0)
#endif

#if 1
#elif 1 / 0
#elif
#endif
