set(THIRD_PARTY_ARCHITECTURE_CMAKE
    "${CMAKE_CURRENT_LIST_DIR}/architectures/${CMAKE_SYSTEM_PROCESSOR}/CMakeLists.txt"
)

if(NOT EXISTS "${THIRD_PARTY_ARCHITECTURE_CMAKE}")
    message(FATAL_ERROR
        "No third-party configuration exists for architecture '${CMAKE_SYSTEM_PROCESSOR}'. "
        "Expected '${THIRD_PARTY_ARCHITECTURE_CMAKE}'."
    )
endif()

include("${THIRD_PARTY_ARCHITECTURE_CMAKE}")
add_library(LFS 
	LittleFS/lfs.c
	LittleFS/lfs_util.c
)
target_compile_options(LFS PRIVATE
	-include
	${CMAKE_CURRENT_SOURCE_DIR}/lfs_config.h
)

# gcc for __popcountsi2
target_link_libraries(LFS PRIVATE HAL gcc)

set(LFS_CONFIG_DIR ${CMAKE_CURRENT_LIST_DIR})
message(STATUS "LFS_CONFIG_DIR: ${LFS_CONFIG_DIR}")

target_include_directories(LFS PUBLIC 
	${CMAKE_CURRENT_SOURCE_DIR}/LittleFS
	${PROJECT_SOURCE_DIR}/util
	${LFS_CONFIG_DIR}
	${PROJECT_SOURCE_DIR}
)
