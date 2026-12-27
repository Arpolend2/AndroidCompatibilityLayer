if(NOT DEFINED HELPER_PROJECT OR NOT DEFINED HELPER_OUTPUT)
    message(FATAL_ERROR "Native Store helper build paths are required")
endif()

find_program(GRADLE_EXECUTABLE NAMES gradle)
if(NOT GRADLE_EXECUTABLE)
    message(FATAL_ERROR "Gradle is required to build the Native Store helper APK")
endif()

execute_process(
    COMMAND "${GRADLE_EXECUTABLE}" --no-daemon --project-dir "${HELPER_PROJECT}"
            :app:assembleRelease
    RESULT_VARIABLE gradle_result
)
if(NOT gradle_result EQUAL 0)
    message(FATAL_ERROR "Native Store helper Gradle build failed: ${gradle_result}")
endif()

set(helper_apk "${HELPER_PROJECT}/app/build/outputs/apk/release/app-release-unsigned.apk")
if(NOT EXISTS "${helper_apk}")
    message(FATAL_ERROR "Gradle did not produce the Native Store helper APK")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy "${helper_apk}" "${HELPER_OUTPUT}"
    RESULT_VARIABLE copy_result
)
if(NOT copy_result EQUAL 0)
    message(FATAL_ERROR "Could not stage the Native Store helper APK: ${copy_result}")
endif()
