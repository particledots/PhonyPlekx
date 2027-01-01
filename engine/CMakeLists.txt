# The Phony Plekx audio engine. Plain C++17, no JUCE, no plugin code.
# Later plugins can reuse this folder (the network that goes from a reverb to an echo without a break, the steady endless hold).

add_library(phonyplekx_engine STATIC
    src/Engine.cpp
)

target_include_directories(phonyplekx_engine PUBLIC include)
target_compile_features(phonyplekx_engine PUBLIC cxx_std_17)

if(PHONYPLEKX_BUILD_TESTS)
    add_executable(phonyplekx_engine_test tests/engine_test.cpp)
    target_link_libraries(phonyplekx_engine_test PRIVATE phonyplekx_engine)
    add_test(NAME engine COMMAND phonyplekx_engine_test)
endif()
