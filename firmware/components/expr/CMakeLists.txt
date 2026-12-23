idf_component_register(
    SRCS "expr_adapter.cpp" "tinyexpr/tinyexpr.c"
    INCLUDE_DIRS "include" "tinyexpr"
)

# TinyExpr deliberately allocates nodes shorter than sizeof(te_expr); GCC flags that at -O2.
set_source_files_properties("tinyexpr/tinyexpr.c" PROPERTIES COMPILE_OPTIONS "-Wno-array-bounds")
