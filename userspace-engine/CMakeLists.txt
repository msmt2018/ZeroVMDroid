cmake_minimum_required(VERSION 3.22)
project(zerodroid_userspace_engine VERSION 0.1.0 LANGUAGES CXX)

include(CTest)
find_package(Threads REQUIRED)

add_library(zerodroid_userspace_engine STATIC
    src/guest_arm64_abi.cpp
    src/guest_elf_loader.cpp
    src/guest_linker.cpp
    src/guest_linker_config.cpp
    src/guest_property_area.cpp
    src/guest_property_area_image.cpp
    src/guest_property_area_image_builder.cpp
    src/guest_property_area_mapping.cpp
    src/guest_property_contexts.cpp
    src/guest_property_contexts_loader.cpp
    src/guest_property_authorization_policy.cpp
    src/guest_property_service_protocol.cpp
    src/guest_property_service_client.cpp
    src/guest_property_service_socket_transport.cpp
    src/guest_property_service_daemon.cpp
    src/guest_property_peer_credentials.cpp
    src/guest_property_service_connection.cpp
    src/guest_property_service_listener.cpp
    src/guest_property_service_runtime.cpp
    src/guest_object_graph.cpp
    src/guest_fd_table.cpp
    src/guest_process.cpp
    src/guest_initial_stack.cpp
    src/guest_memory.cpp
    src/runtime_instance.cpp
    src/syscall_dispatcher.cpp
)

target_include_directories(zerodroid_userspace_engine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(zerodroid_userspace_engine PUBLIC cxx_std_17)
target_link_libraries(zerodroid_userspace_engine PUBLIC Threads::Threads)

target_compile_options(zerodroid_userspace_engine
    PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
)

if(BUILD_TESTING)
    # The test programs use assert() as their lightweight assertion facility.
    # Keep assertions enabled in Release configurations as well.
    add_compile_options(-UNDEBUG)

    add_executable(zerodroid_userspace_engine_tests
        tests/engine_tests.cpp
    )
    target_link_libraries(zerodroid_userspace_engine_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_userspace_engine_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_userspace_engine_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(NAME zerodroid_userspace_engine_tests COMMAND zerodroid_userspace_engine_tests)

    add_executable(zerodroid_guest_property_tests
        tests/guest_property_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_tests
        PRIVATE zerodroid_userspace_engine Threads::Threads
    )
    target_compile_features(zerodroid_guest_property_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(NAME zerodroid_guest_property_tests COMMAND zerodroid_guest_property_tests)

    add_executable(zerodroid_guest_property_area_image_tests
        tests/guest_property_area_image_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_area_image_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_area_image_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_area_image_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_area_image_tests
        COMMAND zerodroid_guest_property_area_image_tests
    )


    add_executable(zerodroid_guest_property_area_mapping_tests
        tests/guest_property_area_mapping_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_area_mapping_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_area_mapping_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_area_mapping_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_area_mapping_tests
        COMMAND zerodroid_guest_property_area_mapping_tests
    )
    add_executable(zerodroid_guest_property_service_daemon_tests
        tests/guest_property_service_daemon_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_service_daemon_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_service_daemon_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_service_daemon_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_service_daemon_tests
        COMMAND zerodroid_guest_property_service_daemon_tests
    )

    add_executable(zerodroid_guest_property_service_socket_transport_tests
        tests/guest_property_service_socket_transport_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_service_socket_transport_tests
        PRIVATE zerodroid_userspace_engine Threads::Threads
    )
    target_compile_features(zerodroid_guest_property_service_socket_transport_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_service_socket_transport_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_service_socket_transport_tests
        COMMAND zerodroid_guest_property_service_socket_transport_tests
    )

    add_executable(zerodroid_guest_property_service_protocol_tests
        tests/guest_property_service_protocol_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_service_protocol_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_service_protocol_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_service_protocol_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_service_protocol_tests
        COMMAND zerodroid_guest_property_service_protocol_tests
    )

    add_executable(zerodroid_guest_property_service_connection_tests
        tests/guest_property_service_connection_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_service_connection_tests
        PRIVATE zerodroid_userspace_engine Threads::Threads
    )
    target_compile_features(zerodroid_guest_property_service_connection_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_service_connection_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_service_connection_tests
        COMMAND zerodroid_guest_property_service_connection_tests
    )

    add_executable(zerodroid_guest_property_service_listener_tests
        tests/guest_property_service_listener_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_service_listener_tests
        PRIVATE zerodroid_userspace_engine Threads::Threads
    )
    target_compile_features(zerodroid_guest_property_service_listener_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_service_listener_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_service_listener_tests
        COMMAND zerodroid_guest_property_service_listener_tests
    )

    add_executable(zerodroid_guest_property_contexts_tests
        tests/guest_property_contexts_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_contexts_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_contexts_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_contexts_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_contexts_tests
        COMMAND zerodroid_guest_property_contexts_tests
    )

    add_executable(zerodroid_guest_property_contexts_loader_tests
        tests/guest_property_contexts_loader_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_contexts_loader_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_contexts_loader_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_contexts_loader_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_contexts_loader_tests
        COMMAND zerodroid_guest_property_contexts_loader_tests
    )

    add_executable(zerodroid_guest_property_authorization_policy_tests
        tests/guest_property_authorization_policy_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_authorization_policy_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_authorization_policy_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_authorization_policy_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_authorization_policy_tests
        COMMAND zerodroid_guest_property_authorization_policy_tests
    )

    add_executable(zerodroid_guest_property_peer_credentials_tests
        tests/guest_property_peer_credentials_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_peer_credentials_tests
        PRIVATE zerodroid_userspace_engine
    )
    target_compile_features(zerodroid_guest_property_peer_credentials_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_peer_credentials_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_peer_credentials_tests
        COMMAND zerodroid_guest_property_peer_credentials_tests
    )

    add_executable(zerodroid_guest_property_service_runtime_tests
        tests/guest_property_service_runtime_tests.cpp
    )
    target_link_libraries(zerodroid_guest_property_service_runtime_tests
        PRIVATE zerodroid_userspace_engine Threads::Threads
    )
    target_compile_features(zerodroid_guest_property_service_runtime_tests PRIVATE cxx_std_17)
    target_compile_options(zerodroid_guest_property_service_runtime_tests
        PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    )
    add_test(
        NAME zerodroid_guest_property_service_runtime_tests
        COMMAND zerodroid_guest_property_service_runtime_tests
    )
endif()
