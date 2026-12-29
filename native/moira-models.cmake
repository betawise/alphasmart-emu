# SPDX-License-Identifier: GPL-3.0-or-later
# Apply the model restriction to the build copy only. The upstream core
# registers all three execution tables via a runtime model selector.
option(MOIRA_68000_ONLY "Build only Moira's 68000 instruction handlers" ON)

function(configure_moira_models source destination)
    foreach(name Moira.cpp MoiraInit_cpp.h)
        set(path "${source}/${name}")
        if(NOT MOIRA_68000_ONLY)
            configure_file("${path}" "${destination}/${name}" COPYONLY)
            continue()
        endif()
        file(SHA256 "${path}" digest)
        file(READ "${path}" code)
        if(name STREQUAL "Moira.cpp")
            if(NOT digest STREQUAL "7819ae8ebd941b594dfca57f35d90cc8142f4f4a70b9668449a84bb4e966c7d7")
                message(FATAL_ERROR "Check the pinned Moira model selector")
            endif()
            # Reject an unsupported model before mutating any CPU state.
            set(selector "Moira::setModel(CPUModel cpu, CPUModel dasm)\n{")
            string(REPLACE "${selector}" "${selector}
    if (cpu != CPUModel::M68000 || dasm != CPUModel::M68000)
        throw std::invalid_argument(\"Moira was built for the 68000 only\");" code "${code}")
        else()
            if(NOT digest STREQUAL "b01eb0aeb46c86d8364ddde4789e94d4b6e65b4181ee028d32a3c0d56ec38962")
                message(FATAL_ERROR "Check the pinned Moira jump tables")
            endif()
            foreach(core C68010 C68020)
                foreach(kind cpu dasm)
                    string(REPLACE "if (${kind}Core == Core::${core})" "if constexpr (false)"
                           code "${code}")
                endforeach()
            endforeach()
        endif()
        file(WRITE "${destination}/${name}.in" "${code}")
        configure_file("${destination}/${name}.in" "${destination}/${name}" COPYONLY)
    endforeach()
endfunction()
