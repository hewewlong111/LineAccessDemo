add_executable(access_server main.cpp store.cpp store.h)
target_link_libraries(access_server PRIVATE access_wire Qt6::Core Qt6::Network Qt6::Sql)
