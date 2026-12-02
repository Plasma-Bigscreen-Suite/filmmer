# SPDX-FileCopyrightText: 2026 shreyasajj
#
# SPDX-License-Identifier: BSD-2-Clause

# Tests against the TVHeadend of tvheadend/, at the address in
# FLIMMER_TEST_TVHEADEND; they are skipped without it. Run only these with
# "ctest -L integration".
foreach(test test_live_tvheadendsource test_live_m3usource)
    flimmer_add_test(
        ${test}
        SOURCES ${flimmer_source_files} livetvheadend.h
        LIBRARIES Qt6::Core Qt6::Network
    )
    set_tests_properties(${test} PROPERTIES LABELS integration TIMEOUT 300)
endforeach()
