/*
 *  r3i6nos: the R36S pad as a DOS keyboard and mouse.
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  DOSBox's mapper can press keys from joystick buttons but cannot move the mouse with a stick, so the pad is read here, by the
 *  raw button and axis numbers measured on the unit (docs/hardware-findings.md), following r3i6nos's input mapping where it fits a
 *  DOS program (docs/DOS-APPS.md, "The pad"). Select and Start held for two seconds leave the emulator.
 *
 *  R3I6NOS_PAD=1 turns it on. R3I6NOS_PAD_MAP names a file of "button = key" lines that replace the defaults.
 *  R3I6NOS_PAD_SCRIPT (tests) names a file of "ms button N 0|1" and "ms axis N value" lines played as if from the pad.
 */

#include "r3_pad.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "keyboard.h"
#include "logging.h"
#include "mouse.h"
#include "video.h"

namespace {

enum Button { B, A, X, Y, L1, R1, L2, R2, Up, Down, Left, Right, Select, Start, L3, R3, Fn, Buttons };
const char* const ButtonNames[Buttons] = {"b", "a", "x", "y", "l1", "r1", "l2", "r2", "up", "down", "left", "right", "select", "start", "l3", "r3", "fn"};

struct Action {
	enum Kind { None, Key, Click, Increase } kind = None;
	KBD_KEYS key                                  = KBD_NONE;
	MouseButtonId click                           = MouseButtonId::Left;
};

Action key(const KBD_KEYS k)
{
	return {Action::Key, k, MouseButtonId::Left};
}
Action click(const MouseButtonId c)
{
	return {Action::Click, KBD_NONE, c};
}

constexpr float Dead        = 0.35f; // of an axis's travel
constexpr float StepsASec   = 6.0f;  // the right stick's selection at full
constexpr float PixelsASec  = 120.0f;
constexpr float Increased   = 3.0f; // R1 held: the pointer this much faster
constexpr uint32_t ExitHold = 2000;
constexpr uint32_t TapMs    = 40;

struct Scripted {
	uint32_t at = 0;
	SDL_Event event = {};
};

struct Pad {
	const bool on = std::getenv("R3I6NOS_PAD") != nullptr;
	bool ready    = false;
	Action map[Buttons] = {key(KBD_esc), key(KBD_enter), key(KBD_backspace), key(KBD_tab), key(KBD_leftalt),
	                       {Action::Increase, KBD_NONE, MouseButtonId::Left}, key(KBD_leftshift), key(KBD_leftctrl), key(KBD_up),
	                       key(KBD_down), key(KBD_left), key(KBD_right), click(MouseButtonId::Left), click(MouseButtonId::Right),
	                       click(MouseButtonId::Left), key(KBD_space), key(KBD_f1)};
	bool held[Buttons]      = {};
	Action sent[Buttons]    = {};   // what a held button pressed, so that its release lets go of the same
	float axis[4]           = {};
	float pointer_x = 320.0f, pointer_y = 240.0f, rest_x = 0.0f, rest_y = 0.0f, steps_x = 0.0f, steps_y = 0.0f;
	uint32_t last = 0, began = 0, both_since = 0;
	std::vector<std::pair<uint32_t, KBD_KEYS>> taps = {}; // keys to let go of, and when
	std::vector<Scripted> script                     = {};
	size_t played                                    = 0;
} pad;

KBD_KEYS key_named(const std::string& name)
{
	static const std::map<std::string, KBD_KEYS> named = {
	        {"esc", KBD_esc},         {"enter", KBD_enter},   {"space", KBD_space},     {"tab", KBD_tab},       {"backspace", KBD_backspace},
	        {"up", KBD_up},           {"down", KBD_down},     {"left", KBD_left},       {"right", KBD_right},   {"home", KBD_home},
	        {"end", KBD_end},         {"pgup", KBD_pageup},   {"pgdn", KBD_pagedown},   {"insert", KBD_insert}, {"delete", KBD_delete},
	        {"lshift", KBD_leftshift}, {"lctrl", KBD_leftctrl}, {"lalt", KBD_leftalt},  {"minus", KBD_minus},   {"equals", KBD_equals},
	        {"comma", KBD_comma},     {"period", KBD_period}, {"slash", KBD_slash},     {"f1", KBD_f1},         {"f2", KBD_f2},
	        {"f3", KBD_f3},           {"f4", KBD_f4},         {"f5", KBD_f5},           {"f6", KBD_f6},         {"f7", KBD_f7},
	        {"f8", KBD_f8},           {"f9", KBD_f9},         {"f10", KBD_f10},         {"f11", KBD_f11},       {"f12", KBD_f12},
	        {"0", KBD_0},             {"1", KBD_1},           {"2", KBD_2},             {"3", KBD_3},           {"4", KBD_4},
	        {"5", KBD_5},             {"6", KBD_6},           {"7", KBD_7},             {"8", KBD_8},           {"9", KBD_9},
	        {"a", KBD_a},             {"b", KBD_b},           {"c", KBD_c},             {"d", KBD_d},           {"e", KBD_e},
	        {"f", KBD_f},             {"g", KBD_g},           {"h", KBD_h},             {"i", KBD_i},           {"j", KBD_j},
	        {"k", KBD_k},             {"l", KBD_l},           {"m", KBD_m},             {"n", KBD_n},           {"o", KBD_o},
	        {"p", KBD_p},             {"q", KBD_q},           {"r", KBD_r},             {"s", KBD_s},           {"t", KBD_t},
	        {"u", KBD_u},             {"v", KBD_v},           {"w", KBD_w},             {"x", KBD_x},           {"y", KBD_y},
	        {"z", KBD_z}};
	const auto found = named.find(name);
	return found == named.end() ? KBD_NONE : found->second;
}

std::string lowered(std::string text)
{
	std::string out;
	for (const char c : text) {
		if (c != ' ' && c != '\t' && c != '\r') {
			out += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
		}
	}
	return out;
}

void read_map(const char* path)
{
	std::ifstream file(path);
	std::string line;
	while (std::getline(file, line)) {
		const auto text  = lowered(line.substr(0, line.find('#')));
		const auto equal = text.find('=');
		if (equal == std::string::npos) {
			continue;
		}
		const auto name = text.substr(0, equal);
		const auto what = text.substr(equal + 1);
		for (int i = 0; i < Buttons; ++i) {
			if (name != ButtonNames[i]) {
				continue;
			}
			if (what == "none") {
				pad.map[i] = {};
			} else if (what == "mouse-left") {
				pad.map[i] = click(MouseButtonId::Left);
			} else if (what == "mouse-right") {
				pad.map[i] = click(MouseButtonId::Right);
			} else if (what == "mouse-middle") {
				pad.map[i] = click(MouseButtonId::Middle);
			} else if (what == "increase") {
				pad.map[i] = {Action::Increase, KBD_NONE, MouseButtonId::Left};
			} else if (key_named(what) != KBD_NONE) {
				pad.map[i] = key(key_named(what));
			} else {
				LOG_WARNING("PAD: unknown key '%s' for %s", what.c_str(), name.c_str());
			}
		}
	}
}

void read_script(const char* path)
{
	std::ifstream file(path);
	std::string line;
	while (std::getline(file, line)) {
		std::istringstream words(line);
		uint32_t at = 0;
		std::string kind;
		int number = 0, value = 0;
		if (!(words >> at >> kind >> number >> value)) {
			continue;
		}
		Scripted s;
		s.at = at;
		if (kind == "button") {
			s.event.type           = value ? SDL_JOYBUTTONDOWN : SDL_JOYBUTTONUP;
			s.event.jbutton.button = static_cast<uint8_t>(number);
		} else {
			s.event.type       = SDL_JOYAXISMOTION;
			s.event.jaxis.axis = static_cast<uint8_t>(number);
			s.event.jaxis.value = static_cast<int16_t>(value);
		}
		pad.script.push_back(s);
	}
}

void start()
{
	pad.ready = true;
	pad.began = pad.last = SDL_GetTicks();
	if (const auto path = std::getenv("R3I6NOS_PAD_MAP")) {
		read_map(path);
	}
	if (const auto path = std::getenv("R3I6NOS_PAD_SCRIPT")) {
		read_script(path);
	}
	if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) == 0 && SDL_NumJoysticks() > 0 && SDL_JoystickOpen(0)) {
		LOG_MSG("PAD: r3i6nos reads '%s'", SDL_JoystickNameForIndex(0));
	} else {
		LOG_MSG("PAD: r3i6nos is on; no joystick found yet");
	}
	SDL_JoystickEventState(SDL_ENABLE);
}

bool increased()
{
	for (int i = 0; i < Buttons; ++i) {
		if (pad.held[i] && pad.map[i].kind == Action::Increase) {
			return true;
		}
	}
	return false;
}

KBD_KEYS with_increase(const KBD_KEYS k)
{
	if (!increased()) {
		return k;
	}
	switch (k) {
	case KBD_up: return KBD_pageup;
	case KBD_down: return KBD_pagedown;
	case KBD_left: return KBD_home;
	case KBD_right: return KBD_end;
	default: return k;
	}
}

void tap(const KBD_KEYS k)
{
	KEYBOARD_AddKey(k, true);
	pad.taps.emplace_back(SDL_GetTicks() + TapMs, k);
}

void button(const int number, const bool down)
{
	if (number < 0 || number >= Buttons || pad.held[number] == down) {
		return;
	}
	pad.held[number] = down;
	if (down) {
		// L1 and R1 together open a program's menu (F10), whatever each does alone
		if ((number == L1 && pad.held[R1]) || (number == R1 && pad.held[L1])) {
			const int other = number == L1 ? R1 : L1;
			if (pad.sent[other].kind == Action::Key) {
				KEYBOARD_AddKey(pad.sent[other].key, false);
				pad.sent[other] = {};
			}
			tap(KBD_f10);
			return;
		}
		auto action = pad.map[number];
		if (action.kind == Action::Key) {
			action.key = with_increase(action.key);
			KEYBOARD_AddKey(action.key, true);
		} else if (action.kind == Action::Click) {
			MOUSE_EventButton(action.click, true);
		}
		pad.sent[number] = action;
	} else {
		const auto action = pad.sent[number];
		if (action.kind == Action::Key) {
			KEYBOARD_AddKey(action.key, false);
		} else if (action.kind == Action::Click) {
			MOUSE_EventButton(action.click, false);
		}
		pad.sent[number] = {};
	}
}

// how far past the dead zone, 0 to 1, keeping the sign
float pushed(const float value)
{
	const float size = std::fabs(value);
	if (size <= Dead) {
		return 0.0f;
	}
	return std::copysign(std::min(1.0f, (size - Dead) / (1.0f - Dead)), value);
}

void sticks(const float seconds)
{
	// the left stick moves the pointer
	const float speed = PixelsASec * (increased() ? Increased : 1.0f) * seconds;
	pad.rest_x += pushed(pad.axis[0]) * speed;
	pad.rest_y += pushed(pad.axis[1]) * speed;
	const float dx = std::trunc(pad.rest_x), dy = std::trunc(pad.rest_y);
	if (dx != 0.0f || dy != 0.0f) {
		pad.rest_x -= dx;
		pad.rest_y -= dy;
		pad.pointer_x = std::clamp(pad.pointer_x + dx, 0.0f, 639.0f);
		pad.pointer_y = std::clamp(pad.pointer_y + dy, 0.0f, 479.0f);
		MOUSE_EventMoved(dx, dy, static_cast<int32_t>(pad.pointer_x), static_cast<int32_t>(pad.pointer_y));
	}
	// the right stick steps the selection, as the D-pad does
	const auto step = [&](float& kept, const float value, const KBD_KEYS back, const KBD_KEYS forth) {
		const float amount = pushed(value);
		if (amount == 0.0f) {
			kept = 0.0f;
			return;
		}
		if (kept == 0.0f) {
			kept = std::copysign(0.999f, amount); // the first step comes at once
		}
		kept += amount * StepsASec * seconds;
		if (std::fabs(kept) >= 1.0f) {
			tap(with_increase(kept > 0 ? forth : back));
			kept -= std::copysign(1.0f, kept);
			if (kept == 0.0f) {
				kept = std::copysign(0.001f, amount);
			}
		}
	};
	step(pad.steps_x, pad.axis[2], KBD_left, KBD_right);
	step(pad.steps_y, pad.axis[3], KBD_up, KBD_down);
}

} // namespace

bool r3_pad_event(const SDL_Event& event)
{
	if (!pad.on) {
		return false;
	}
	switch (event.type) {
	case SDL_JOYBUTTONDOWN:
	case SDL_JOYBUTTONUP: button(event.jbutton.button, event.type == SDL_JOYBUTTONDOWN); return true;
	case SDL_JOYAXISMOTION:
		if (event.jaxis.axis < 4) {
			pad.axis[event.jaxis.axis] = std::max(-1.0f, event.jaxis.value / 32767.0f);
		}
		return true;
	case SDL_JOYDEVICEADDED: SDL_JoystickOpen(event.jdevice.which); return true;
	case SDL_JOYHATMOTION:
	case SDL_CONTROLLERAXISMOTION:
	case SDL_CONTROLLERBUTTONDOWN:
	case SDL_CONTROLLERBUTTONUP: return true; // the R36S has no hat, and the pad is read raw
	default: return false;
	}
}

void r3_pad_tick()
{
	if (!pad.on) {
		return;
	}
	if (!pad.ready) {
		start();
	}
	const uint32_t now = SDL_GetTicks();
	while (pad.played < pad.script.size() && now - pad.began >= pad.script[pad.played].at) {
		SDL_Event event = pad.script[pad.played++].event;
		SDL_PushEvent(&event);
	}
	for (size_t i = 0; i < pad.taps.size();) {
		if (SDL_TICKS_PASSED(now, pad.taps[i].first)) {
			KEYBOARD_AddKey(pad.taps[i].second, false);
			pad.taps.erase(pad.taps.begin() + static_cast<long>(i));
		} else {
			++i;
		}
	}
	if (now - pad.last >= 8) {
		sticks(std::min(0.1f, (now - pad.last) / 1000.0f));
		pad.last = now;
	}
	if (pad.held[Select] && pad.held[Start]) {
		if (!pad.both_since) {
			pad.both_since = now ? now : 1;
		} else if (now - pad.both_since >= ExitHold) {
			LOG_MSG("PAD: Select and Start held, leaving");
			GFX_RequestExit(true);
			pad.both_since = 0;
		}
	} else {
		pad.both_since = 0;
	}
}
