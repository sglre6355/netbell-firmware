# Turns NETBELL_SIGNING_KEY into the two signing options and adds them to the configuration defaults.
#
# An existing sdkconfig would win over the defaults and keep an old state, so its lines for these two
# options are dropped first.

set(signing_options CONFIG_SECURE_BOOT_BUILD_SIGNED_BINARIES CONFIG_SECURE_BOOT_SIGNING_KEY)

if(NOT DEFINED NETBELL_SIGNING_KEY)
    set(NETBELL_SIGNING_KEY "$ENV{NETBELL_SIGNING_KEY}")
endif()

if(NETBELL_SIGNING_KEY)
    if(NOT EXISTS "${NETBELL_SIGNING_KEY}")
        message(FATAL_ERROR "NETBELL_SIGNING_KEY names a file that does not exist: ${NETBELL_SIGNING_KEY}")
    endif()
    set(signing_defaults "CONFIG_SECURE_BOOT_BUILD_SIGNED_BINARIES=y
CONFIG_SECURE_BOOT_SIGNING_KEY=\"${NETBELL_SIGNING_KEY}\"
")
else()
    message(WARNING "NETBELL_SIGNING_KEY is not set: the image will be UNSIGNED. "
                    "A clock that runs an unsigned image cannot be updated.")
    set(signing_defaults "CONFIG_SECURE_BOOT_BUILD_SIGNED_BINARIES=n
")
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/sdkconfig")
    file(READ "${CMAKE_SOURCE_DIR}/sdkconfig" sdkconfig)
    set(stripped "${sdkconfig}")
    foreach(option ${signing_options})
        string(REGEX REPLACE "(^|\n)(# )?${option}[= ][^\n]*" "" stripped "${stripped}")
    endforeach()
    if(NOT stripped STREQUAL sdkconfig)
        file(WRITE "${CMAKE_SOURCE_DIR}/sdkconfig" "${stripped}")
    endif()
endif()

file(WRITE "${CMAKE_BINARY_DIR}/signing.defaults" "${signing_defaults}")
set(SDKCONFIG_DEFAULTS "${CMAKE_SOURCE_DIR}/sdkconfig.defaults;${CMAKE_BINARY_DIR}/signing.defaults")
