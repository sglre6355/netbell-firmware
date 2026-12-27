# Shared by the firmware and the tests on the PC
set(core_sources
    ${CMAKE_CURRENT_LIST_DIR}/src/active_alarm.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/alarm.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/alarm_book.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/alarm_rules.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/core.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/date.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/settings_store.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/text.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/time_zone.cpp)
