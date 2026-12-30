# A readable unknown dump must reach the digest check, even on non-Korean Windows.
set(root "${CMAKE_CURRENT_BINARY_DIR}/unicode-rom-test")
set(rom "${root}/한국판 테스트.nds")
file(WRITE "${rom}" "012345678901AZEK")
file(SHA1 "${rom}" digest)
execute_process(COMMAND "${LAUNCHER}" --data-dir "${root}" --install "${rom}"
                RESULT_VARIABLE result ERROR_VARIABLE error TIMEOUT 20)
file(REMOVE "${rom}")
if(NOT result STREQUAL "3" OR NOT error MATCHES "${digest}")
  message(FATAL_ERROR "Unexpected install result ${result}: ${error}")
endif()
