add_library(libfpp STATIC
    driver/driver.c
    driver/target.c
    lexer/pp_lexer.c
    lexer/pp_token.c
    libs/arena.c
    libs/intern.c
    libs/linux/rbtree.c
    libs/printf.c
    mpx/mpf.c
    mpx/mpi.c
    mpx/mps.c
    parser/pp_parser.c
    parser/pp_parser_expr.c
    parser/pp_parser_stmt.c
    report/report.c
    report/source.c
)
set_target_properties(libfpp PROPERTIES OUTPUT_NAME "fpp")
target_link_libraries(libfpp PRIVATE fcc_options)
