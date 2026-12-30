add_library(libfcc STATIC
    abi/aarch64.c
    abi/abi.c
    abi/x86_64.c
    ast/ast.c
    ast/ast_decl.c
    ast/ast_expr.c
    ast/ast_stmt.c
    ast/ast_type.c
    codegen/codegen.c
    codegen/codegen_decl.c
    codegen/codegen_expr.c
    codegen/codegen_stmt.c
    codegen/codegen_type.c
    hir/hir.c
    lexer/lexer.c
    lexer/token.c
    lir/lir.c
    lir/lirgen.c
    mir/mir.c
    mir/mirgen.c
    parser/parser.c
    parser/parser_decl.c
    parser/parser_expr.c
    parser/parser_stmt.c
    parser/parser_type.c
)
set_target_properties(libfcc PROPERTIES OUTPUT_NAME "fcc")
target_link_libraries(libfcc PRIVATE fcc_options libfpp)

add_executable(fcc main.c)
set_target_properties(fcc PROPERTIES ENABLE_EXPORTS ON)
target_link_libraries(fcc PRIVATE fcc_options libfcc libfbe)
