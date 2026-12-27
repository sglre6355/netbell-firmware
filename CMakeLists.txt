cmake_minimum_required(VERSION 3.22)

# docs/build.md#signing-key: the environment variable NETBELL_SIGNING_KEY decides whether the image
# is signed. idf_ext.py passes it on as a cache entry, so that a change is noticed.
include(cmake/signing.cmake)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(netbell)
