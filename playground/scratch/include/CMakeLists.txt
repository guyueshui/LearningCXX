add_library(utils SHARED
    utils.cpp my-timer.cpp simple_log.cpp thread_pool.cpp
    str_utils.cpp binary-tree.cpp
    )
# 仅 utils 自身源码按 C++20 编译（PRIVATE，不使用者的标准不被抬高）
target_compile_features(utils PRIVATE cxx_std_23)
set_target_properties(utils PROPERTIES
    CXX_STANDARD 23
    CXX_EXTENSIONS OFF        # 禁用编译器扩展（用 -std=c++20 而非 gnu++20）
    CXX_STANDARD_REQUIRED ON  # 不允许回退到更低标准
)
# target_compile_definitions(utils PUBLIC YDEBUG)