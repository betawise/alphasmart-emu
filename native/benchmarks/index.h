// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

// For the 68000 instruction families in the v1 corpus, report the word
// offsets of brief index extensions. MOVE may have two. Later CPUs use
// bits 10..8 for scaling and full extensions, changing the decode.
template<class Visit>
void VisitIndexes(uint16_t op, Visit visit) {
    unsigned group = op >> 12;
    // Branches, MOVEQ, line A/F, register shifts, and the miscellaneous
    // $4e00..$4e7f instructions do not encode an indexed EA here.
    if(group == 6 || group == 7 || group == 10 || group == 15 ||
       (group == 14 && (op & 0xc0) != 0xc0) || (op & 0xff80) == 0x4e00)
        return;
    unsigned ea = op & 63;
    if(ea / 8 == 6 || ea == 59) {
        unsigned offset = 1;
        if((op & 0xfb80) == 0x4880 || (op & 0xff00) == 0x0800) {
            ++offset; // MOVEM register mask or immediate bit number
        } else if(group == 0 && !(op & 0x0100)) {
            offset += (op & 0xc0) == 0x80 ? 2 : 1; // immediate operand
        }
        visit(offset);
    }
    if(group >= 1 && group <= 3 && ((op >> 6) & 7) == 6) {
        // Absolute long and MOVE.L immediate consume two source words.
        unsigned words = ea == 57 || (ea == 60 && group == 2) ? 2 : unsigned(ea >= 40);
        visit(1 + words);
    }
}
