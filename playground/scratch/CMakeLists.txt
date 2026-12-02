file(GLOB demo_srcs *.cpp)
# message(STATUS "listing source...\n" ${demo_srcs})
foreach(srcfile IN LISTS demo_srcs)
    get_filename_component(elfname ${srcfile} NAME_WE)
    message(STATUS "compile ${srcfile} ..to.. ${elfname}")
    add_executable(${elfname} ${srcfile})
endforeach()

# 引用了自定义头文件的，只需链接 utils 库；
# 不要把 include/ 下的 .cpp 再塞进可执行目标（会被用该目标的 flag 二次编译）
target_link_libraries(balance-tree PRIVATE utils)
target_link_libraries(vtest utils)

# use asan to detect memory leak
add_library(_asan INTERFACE)
target_compile_options(_asan INTERFACE
    -O0 -g
    -fsanitize=address,leak
    -fno-omit-frame-pointer
)
target_link_options(_asan INTERFACE -fsanitize=address,leak)

target_link_libraries(test_my_vector PRIVATE _asan)
target_link_libraries(test_my_spsc PRIVATE _asan)
target_link_libraries(test_timer PRIVATE utils _asan)
target_link_libraries(test_logger PRIVATE utils _asan)
target_link_libraries(test_workthread PRIVATE utils _asan)
target_link_libraries(test_objpool PRIVATE _asan)
target_link_libraries(test_threadpool PRIVATE utils)

add_subdirectory(include)