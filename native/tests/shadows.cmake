# Run explicitly on a system with a display. Hold the camera and simulation
# time constant within each pair so that only the shadow pass changes.
foreach(scene IN ITEMS sail build)
    foreach(mode IN ITEMS lit unshadowed)
        set(flags)
        if(mode STREQUAL "unshadowed")
            list(APPEND flags --noshadow)
        endif()
        set(image "check-${scene}-${mode}.png")
        execute_process(
            COMMAND "${GAME}" --scene "${scene}" --head 0.6 --shot-frames 10 --shot "${image}" ${flags}
            COMMAND_ERROR_IS_FATAL ANY
            TIMEOUT 60
        )
        file(READ "${image}" signature LIMIT 8 HEX)
        if(NOT signature STREQUAL "89504e470d0a1a0a")
            message(FATAL_ERROR "${image} is not a PNG")
        endif()
    endforeach()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files
        "check-${scene}-lit.png" "check-${scene}-unshadowed.png" RESULT_VARIABLE difference)
    if(NOT difference EQUAL 1)
        message(FATAL_ERROR "Expected --noshadow to change the ${scene} frame")
    endif()
    message(STATUS "Shadow toggle changed the ${scene} frame")
endforeach()
