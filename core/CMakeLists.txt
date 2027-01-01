cmake_minimum_required(VERSION 3.16)
project(pavillion_core C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Shown version and release date for system.version. The page and the shell
# compose the same 0.phase.build. The core does not read these files at runtime.
set(PAV_REPO ${CMAKE_CURRENT_SOURCE_DIR}/..)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${PAV_REPO}/PAVILLION_BUILD
    ${PAV_REPO}/ui/src/version.js
    ${PAV_REPO}/src-tauri/build.rs)
set(PAV_BUILD_TEXT "1")
if(EXISTS ${PAV_REPO}/PAVILLION_BUILD)
    file(READ ${PAV_REPO}/PAVILLION_BUILD PAV_BUILD_TEXT)
    string(STRIP "${PAV_BUILD_TEXT}" PAV_BUILD_TEXT)
endif()
file(READ ${PAV_REPO}/ui/src/version.js PAV_VERSION_JS)
if(NOT PAV_VERSION_JS MATCHES "APP_PHASE = \"([0-9]+\\.[0-9]+)\"")
    message(FATAL_ERROR "APP_PHASE is missing from ui/src/version.js")
endif()
set(PAV_PHASE ${CMAKE_MATCH_1})
file(READ ${PAV_REPO}/src-tauri/build.rs PAV_BUILD_RS)
if(NOT PAV_BUILD_RS MATCHES "release_date = \"([0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9])\"")
    message(FATAL_ERROR "release_date is missing from src-tauri/build.rs")
endif()
set(PAV_RELEASE_DATE ${CMAKE_MATCH_1})
set(PAV_SHOWN_VERSION "${PAV_PHASE}.${PAV_BUILD_TEXT}")

set(MIGRATION_EMBED ${CMAKE_CURRENT_BINARY_DIR}/migrations_embed.c)
file(GLOB MIGRATION_SQL CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/migrations/*.sql")
add_custom_command(
    OUTPUT ${MIGRATION_EMBED}
    COMMAND ${CMAKE_COMMAND}
        -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/src/migrations
        -DOUT=${MIGRATION_EMBED}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_sql.cmake
    DEPENDS ${MIGRATION_SQL} ${CMAKE_CURRENT_SOURCE_DIR}/embed_sql.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/src/migrations_embed.h
    VERBATIM
)

set(LOG_MIGRATION_EMBED ${CMAKE_CURRENT_BINARY_DIR}/log_migrations_embed.c)
file(GLOB LOG_MIGRATION_SQL CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/migrations/log/*.sql")
add_custom_command(
    OUTPUT ${LOG_MIGRATION_EMBED}
    COMMAND ${CMAKE_COMMAND}
        -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/src/migrations/log
        -DOUT=${LOG_MIGRATION_EMBED}
        -DFUNC=pav_log_migration_table
        -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_sql.cmake
    DEPENDS ${LOG_MIGRATION_SQL} ${CMAKE_CURRENT_SOURCE_DIR}/embed_sql.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/src/migrations_embed.h
    VERBATIM
)

set(ICON_MARK_C ${CMAKE_CURRENT_BINARY_DIR}/icon_mark.c)
add_custom_command(
    OUTPUT ${ICON_MARK_C}
    COMMAND ${CMAKE_COMMAND}
        -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/../ui/public/mark.png
        -DOUT=${ICON_MARK_C}
        -DSYMBOL=pav_icon_mark_png
        -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_bytes.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../ui/public/mark.png
            ${CMAKE_CURRENT_SOURCE_DIR}/embed_bytes.cmake
            ${CMAKE_CURRENT_SOURCE_DIR}/src/icon_mark.h
    VERBATIM
)

add_library(pavillion_core STATIC
    src/pavillion.c
    src/logring.c
    src/dispatch.c
    src/window_state.c
    src/protocol.c
    src/themes.c
    src/cli.c
    src/cfg.c
    src/config.c
    src/config_prefs.c
    src/config_fs.c
    src/store.c
    src/db.c
    src/db_writer.c
    src/db_readpool.c
    src/migrate.c
    ${MIGRATION_EMBED}
    ${LOG_MIGRATION_EMBED}
    src/logdb.c
    src/watchdog.c
    src/activity.c
    src/blobs.c
    src/undo.c
    src/mark.c
    src/cache_usage.c
    src/secret.c
    src/auth_basic.c
    src/account.c
     src/net.c
     src/jmap.c
     src/fts.c
     src/query.c
     src/search.c
     src/search_server.c
     src/sync.c
     src/opqueue.c
     src/message_list.c
     src/thread.c
     src/smartfolder.c
     src/contactsmart.c
     src/mime.c
     src/mime_build.c
     src/body.c
     src/html_embed.c
     src/attach.c
     src/draft.c
     src/signature.c
     src/compose_reply.c
     src/recent.c
     src/text_stats.c
     src/work.c
     src/scheme_pool.c
     src/remote_view.c
     src/remote_cache.c
     src/browser_fetch.c
     src/account_test.c
     src/icon_hosts.c
     src/icon_asset.c
     ${ICON_MARK_C}
     platform/posix/posix.c)
target_include_directories(pavillion_core PUBLIC include)
target_include_directories(pavillion_core PRIVATE platform src ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(pavillion_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_compile_definitions(pavillion_core PRIVATE
    PAV_SHOWN_VERSION="${PAV_SHOWN_VERSION}"
    PAV_RELEASE_DATE="${PAV_RELEASE_DATE}")
target_link_libraries(pavillion_core PUBLIC pthread)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(pavillion_core PRIVATE platform/linux/linux.c platform/posix/srv_resolv.c)
    target_link_libraries(pavillion_core PUBLIC resolv)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBCURL libcurl)
    if(LIBCURL_FOUND)
        target_link_libraries(pavillion_core PUBLIC ${LIBCURL_LIBRARIES})
        target_include_directories(pavillion_core PRIVATE ${LIBCURL_INCLUDE_DIRS})
    endif()
    pkg_check_modules(DBUS dbus-1)
    if(DBUS_FOUND)
        target_sources(pavillion_core PRIVATE platform/linux/wake.c)
        target_compile_definitions(pavillion_core PRIVATE PAV_HAVE_DBUS=1)
        target_include_directories(pavillion_core PRIVATE ${DBUS_INCLUDE_DIRS})
        target_link_libraries(pavillion_core PUBLIC ${DBUS_LIBRARIES})
    endif()
    pkg_check_modules(LIBSECRET libsecret-1)
    if(LIBSECRET_FOUND)
        target_sources(pavillion_core PRIVATE platform/linux/secrets.c)
        target_compile_definitions(pavillion_core PRIVATE PAV_HAVE_LIBSECRET=1)
        target_include_directories(pavillion_core PRIVATE ${LIBSECRET_INCLUDE_DIRS})
        target_link_libraries(pavillion_core PUBLIC ${LIBSECRET_LIBRARIES})
        set(STRONGHOLD_DIR ${CMAKE_CURRENT_SOURCE_DIR}/platform/stronghold)
        set(STRONGHOLD_LIB ${STRONGHOLD_DIR}/target/release/libpav_stronghold.a)
        add_custom_command(
            OUTPUT ${STRONGHOLD_LIB}
            COMMAND cargo build --release --manifest-path ${STRONGHOLD_DIR}/Cargo.toml
            DEPENDS ${STRONGHOLD_DIR}/Cargo.toml ${STRONGHOLD_DIR}/src/lib.rs
            COMMENT "Building Stronghold static library"
            VERBATIM
        )
        add_custom_target(pav_stronghold DEPENDS ${STRONGHOLD_LIB})
        add_dependencies(pavillion_core pav_stronghold)
        target_link_libraries(pavillion_core PUBLIC ${STRONGHOLD_LIB} dl m)
    endif()
else()
    # No macOS backend until G-6. The core CI job links the fake as its host.
    target_sources(pavillion_core PRIVATE platform/fake/fake.c platform/fake/host.c)
    # srv_lookup (G Lock): libresolv on macOS, dnsapi on Windows (MinGW).
    if(APPLE)
        target_sources(pavillion_core PRIVATE platform/posix/srv_resolv.c)
        target_link_libraries(pavillion_core PUBLIC resolv)
    elseif(WIN32)
        target_sources(pavillion_core PRIVATE platform/windows/srv_dnsapi.c)
        target_link_libraries(pavillion_core PUBLIC dnsapi)
    endif()
endif()

# GMime 3. Fedora's gmime-devel is 2.6; the 3.x package is gmime30-devel
# (pkg-config gmime-3.0). This machine keeps 3.2.15 under ~/.local.
if(EXISTS "$ENV{HOME}/.local/lib/pkgconfig/gmime-3.0.pc")
    set(ENV{PKG_CONFIG_PATH} "$ENV{HOME}/.local/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(GMIME REQUIRED gmime-3.0)
target_include_directories(pavillion_core PRIVATE ${GMIME_INCLUDE_DIRS})
target_compile_options(pavillion_core PRIVATE ${GMIME_CFLAGS_OTHER})
target_link_directories(pavillion_core PUBLIC ${GMIME_LIBRARY_DIRS})
target_link_libraries(pavillion_core PUBLIC ${GMIME_LIBRARIES})

# N-2. Lexbor v3.0.0 is vendored. The static archive is linked whole into the
# final binary (Makefile and src-tauri/build.rs). It is not merged into
# libpavillion_core.a: lexbor's objects share basenames across modules.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(LEXBOR_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_TESTS_CPP OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_UTILS OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_WITH_ASAN OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_WITH_MSAN OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_WITH_FUZZER OFF CACHE BOOL "" FORCE)
set(LEXBOR_INSTALL_HEADERS OFF CACHE BOOL "" FORCE)
set(LEXBOR_WITHOUT_THREADS ON CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_WASM OFF CACHE BOOL "" FORCE)
set(LEXBOR_MAKE_PACKAGES_FILES OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lexbor ${CMAKE_CURRENT_BINARY_DIR}/lexbor)
set_target_properties(lexbor_static PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_sources(pavillion_core PRIVATE src/sanitize.c src/css_filter.c)
target_include_directories(pavillion_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lexbor/source)
target_compile_definitions(pavillion_core PRIVATE LEXBOR_STATIC)
