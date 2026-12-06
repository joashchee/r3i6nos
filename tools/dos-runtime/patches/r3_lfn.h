// r3i6nos: the long file name calls (GPL-2.0-or-later)
#pragma once
extern bool r3_lfn_enabled; // [dos] r3_lfn
bool r3_lfn_call(); // handles INT 21h AH=71h for AL; false when the subfunction is not served
