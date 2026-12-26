cmake_minimum_required(VERSION 3.21)
project(QuirewiseRenderInstallConsumer LANGUAGES C CXX)

find_package(QuirewiseRender CONFIG REQUIRED)

add_executable(consumer_c consumer_c.c)
target_compile_features(consumer_c PRIVATE c_std_11)
target_link_libraries(consumer_c PRIVATE Quirewise::Render)

add_executable(consumer_cpp consumer_cpp.cpp)
target_compile_features(consumer_cpp PRIVATE cxx_std_11)
target_link_libraries(consumer_cpp PRIVATE Quirewise::Render)

# Exercise both backend ABIs using only installed headers and libraries.
add_executable(consumer_dispatch ../render_test.c)
target_compile_features(consumer_dispatch PRIVATE c_std_11)
target_link_libraries(consumer_dispatch PRIVATE Quirewise::Render)
