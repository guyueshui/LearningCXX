add_executable(tcproxy
    main.cpp
    config_read.cpp
    sniff_session.cpp
    route.cpp
    )
target_compile_options(tcproxy PRIVATE -Wall -Wextra)
target_link_libraries(tcproxy PRIVATE utils yaml-cpp)