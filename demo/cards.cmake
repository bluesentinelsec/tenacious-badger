# Capture each demo's card: run by `cmake -P` from the badger_demo_cards
# target (demo/CMakeLists.txt). A demo whose sources, files and card time
# have not changed since its card was last captured takes it from the
# cache; the rest are captured, a few at a time, by badger --card.
# Whatever happens, the build goes on: a card that cannot be captured is
# warned about, and the home screen makes one for it.
#
#   -DTB_DEMO=<badger>              the executable
#   -DTB_DEMO_LIST=<file>           one demo a line: NAME;SECONDS;FILE;FILE...
#   -DTB_DEMO_CARDS=<directory>     where the host reads cards: Demo/Cards
#   -DTB_DEMO_CACHE=<directory>     the cards captured, by name and hash
#   -DTB_DEMO_JOBS=<count>          captures at once
#   -DTB_DEMO_ARGUMENTS=<options>   more of badger's options, joined by commas
cmake_minimum_required(VERSION 3.25)

# What a card's hash covers besides its demo's files: changed when the
# capture changes, so that every card is captured again.
set(card_format "card 1: 640 by 360, a tick a frame")
set(card_timeout 90)
set(card_alone_timeout 300)

foreach(required TB_DEMO TB_DEMO_LIST TB_DEMO_CARDS TB_DEMO_CACHE)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "cards.cmake: ${required} is required")
    endif()
endforeach()
if(NOT TB_DEMO_JOBS OR TB_DEMO_JOBS LESS 1)
    set(TB_DEMO_JOBS 1)
endif()
file(MAKE_DIRECTORY "${TB_DEMO_CARDS}" "${TB_DEMO_CACHE}")
string(REPLACE "," ";" card_arguments "${TB_DEMO_ARGUMENTS}")

# A demo's card time, in seconds with up to three decimals, as ticks of
# badger's 60 a second.
function(card_frames seconds variable)
    if(NOT seconds MATCHES "^([0-9]+)(\\.([0-9]?[0-9]?[0-9]?))?$")
        message(WARNING "badger: a card time of '${seconds}' is not seconds; capturing at 2")
        set(${variable} 121 PARENT_SCOPE)
        return()
    endif()
    set(whole "${CMAKE_MATCH_1}")
    string(SUBSTRING "${CMAKE_MATCH_3}000" 0 3 thousandths)
    math(EXPR frames "1 + (${whole} * 1000 + 1${thousandths} - 1000) * 60 / 1000")
    set(${variable} ${frames} PARENT_SCOPE)
endfunction()

file(STRINGS "${TB_DEMO_LIST}" demos)
set(pending "")
foreach(line IN LISTS demos)
    string(REPLACE "|" ";" fields "${line}")
    list(POP_FRONT fields name seconds)
    set(hashed "${card_format}\n${TB_DEMO_ARGUMENTS}\n${seconds}\n")
    foreach(file IN LISTS fields)
        if(EXISTS "${file}")
            file(SHA256 "${file}" file_hash)
            string(APPEND hashed "${file_hash}\n")
        endif()
    endforeach()
    string(SHA256 hash "${hashed}")
    string(SUBSTRING "${hash}" 0 16 hash)
    set(cached "${TB_DEMO_CACHE}/${name}-${hash}.png")
    set(card_${name}_cached "${cached}")
    set(card_${name}_seconds "${seconds}")
    if(EXISTS "${cached}")
        file(COPY_FILE "${cached}" "${TB_DEMO_CARDS}/${name}.png" ONLY_IF_DIFFERENT)
    else()
        list(APPEND pending "${name}")
    endif()
endforeach()

list(LENGTH pending pending_count)
if(pending_count EQUAL 0)
    return()
endif()
message(STATUS "badger: capturing ${pending_count} cards, ${TB_DEMO_JOBS} at a time")

# A batch of captures at once: execute_process runs its commands together. One that the
# time limit stopped beside the others is captured again by itself, with a longer one.
function(card_capture batch timeout)
    set(stopped "")
    set(commands "")
    foreach(name IN LISTS batch)
        card_frames("${card_${name}_seconds}" frames)
        set(captured "${TB_DEMO_CACHE}/${name}.capture.png")
        file(REMOVE "${captured}")
        list(APPEND commands COMMAND "${TB_DEMO}" --demo=${name} --card --frames=${frames}
            "--capture=${captured}" "--log-file=${TB_DEMO_CACHE}/${name}.log" ${card_arguments})
    endforeach()
    execute_process(${commands} TIMEOUT ${timeout} RESULTS_VARIABLE results
        OUTPUT_QUIET ERROR_QUIET)
    foreach(name IN LISTS batch)
        set(captured "${TB_DEMO_CACHE}/${name}.capture.png")
        if(NOT EXISTS "${captured}")
            # A batch that was stopped has one result, whichever of it was slow.
            if("${results}" MATCHES "timeout")
                if(timeout LESS card_alone_timeout)
                    list(APPEND stopped "${name}")
                else()
                    message(WARNING "badger: the card of ${name} was not captured in ${timeout} "
                        "seconds, and the home screen makes one")
                endif()
                continue()
            endif()
            # Why, from the log: its errors and what could not be done.
            set(why "")
            if(EXISTS "${TB_DEMO_CACHE}/${name}.log")
                file(STRINGS "${TB_DEMO_CACHE}/${name}.log" why
                    REGEX "error|could not|cannot|not implemented|no window|no renderer")
                list(JOIN why "\n  " why)
            endif()
            message(WARNING "badger: the card of ${name} could not be captured, and the home "
                "screen makes one; ${TB_DEMO_CACHE}/${name}.log says why:\n  ${why}")
            continue()
        endif()
        file(GLOB stale "${TB_DEMO_CACHE}/${name}-*.png")
        if(stale)
            file(REMOVE ${stale})
        endif()
        file(RENAME "${captured}" "${card_${name}_cached}")
        file(COPY_FILE "${card_${name}_cached}" "${TB_DEMO_CARDS}/${name}.png")
    endforeach()
    foreach(name IN LISTS stopped)
        card_capture("${name}" ${card_alone_timeout})
    endforeach()
endfunction()

set(batch "")
foreach(name IN LISTS pending)
    list(APPEND batch "${name}")
    list(LENGTH batch batch_count)
    if(batch_count EQUAL TB_DEMO_JOBS)
        card_capture("${batch}" ${card_timeout})
        set(batch "")
    endif()
endforeach()
if(batch)
    card_capture("${batch}" ${card_timeout})
endif()
