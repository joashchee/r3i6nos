// r3i6nos: the R36S pad as a DOS keyboard and mouse (GPL-2.0-or-later); on only with R3I6NOS_PAD set
#pragma once
union SDL_Event;
bool r3_pad_event(const SDL_Event& event); // true when the event was the pad's and is used up
void r3_pad_tick();                         // each look for host events: sticks, taps, the way out
