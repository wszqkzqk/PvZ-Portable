/*
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This file is part of PvZ-Portable.
 *
 * PvZ-Portable is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * PvZ-Portable is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with PvZ-Portable. If not, see <https://www.gnu.org/licenses/>.
 */

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>

#include "SexyAppBase.h"
#include "graphics/GLInterface.h"
#include "widget/WidgetManager.h"
#include "misc/KeyCodes.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

EM_JS(void, WasmStartSoftKeyboard, (), {
	var input = document.getElementById('pvzp-soft-keyboard');
	if (!input) return;

	if (!input.wasmSoftKeyboardState) {
		var state = {
			active: false,
			pendingChars: [],
			pendingKeys: [],
			lastValue: ""
		};

		function syncInputValue() {
			if (!state.active) return;

			var nextValue = input.value || "";
			var lastChars = Array.from(state.lastValue); // diff by code point: one backspace deletes one code point
			var nextChars = Array.from(nextValue);
			var prefixLen = 0;
			while (prefixLen < lastChars.length && prefixLen < nextChars.length
				&& lastChars[prefixLen] === nextChars[prefixLen]) {
				prefixLen++;
			}

			for (var i = lastChars.length; i > prefixLen; --i) {
				state.pendingKeys.push(8);
			}

			for (const ch of nextChars.slice(prefixLen)) {
				var charCode = ch.codePointAt(0);
				if (charCode > 0 && charCode <= 0x7f) {
					state.pendingChars.push(charCode);
				} else if (charCode > 0x7f) {
					var bytes = new TextEncoder().encode(ch);
					for (var k = 0; k < bytes.length; ++k) {
						state.pendingChars.push(bytes[k]);
					}
				}
			}

			state.lastValue = nextValue;
		}

		input.addEventListener('input', syncInputValue);
		input.addEventListener('keydown', function(event) {
			if (!state.active) return;

			switch (event.key) {
				case 'Enter':
					state.pendingKeys.push(13);
					event.preventDefault();
					break;
				case 'Escape':
					state.pendingKeys.push(27);
					event.preventDefault();
					break;
				case 'Tab':
					state.pendingKeys.push(9);
					event.preventDefault();
					break;
				case 'Delete':
					state.pendingKeys.push(46);
					event.preventDefault();
					break;
				case 'ArrowLeft':
					state.pendingKeys.push(37);
					event.preventDefault();
					break;
				case 'ArrowRight':
					state.pendingKeys.push(39);
					event.preventDefault();
					break;
				case 'Home':
					state.pendingKeys.push(36);
					event.preventDefault();
					break;
				case 'End':
					state.pendingKeys.push(35);
					event.preventDefault();
					break;
			}
		});

		input.wasmSoftKeyboardState = state;
	}

	var state = input.wasmSoftKeyboardState;
	state.active = true;
	state.pendingChars.length = 0;
	state.pendingKeys.length = 0;
	state.lastValue = "";
	input.value = "";
	if (typeof input.focus === 'function') {
		input.focus();
	}
	if (typeof input.setSelectionRange === 'function') {
		input.setSelectionRange(0, 0);
	}
});

EM_JS(void, WasmStopSoftKeyboard, (), {
	var input = document.getElementById('pvzp-soft-keyboard');
	if (!input) return;
	var state = input.wasmSoftKeyboardState;
	if (state) {
		state.active = false;
		state.pendingChars.length = 0;
		state.pendingKeys.length = 0;
		state.lastValue = "";
	}
	input.value = "";
	if (typeof input.blur === 'function') {
		input.blur();
	}
	if (Module.canvas && typeof Module.canvas.focus === 'function') {
		Module.canvas.focus();
	}
});

EM_JS(int, WasmPopSoftKeyboardChar, (), {
	var input = document.getElementById('pvzp-soft-keyboard');
	var state = input && input.wasmSoftKeyboardState;
	if (!state || state.pendingChars.length === 0) return 0;
	return state.pendingChars.shift();
});

EM_JS(int, WasmPopSoftKeyboardKey, (), {
	var input = document.getElementById('pvzp-soft-keyboard');
	var state = input && input.wasmSoftKeyboardState;
	if (!state || state.pendingKeys.length === 0) return 0;
	return state.pendingKeys.shift();
});

EM_JS(int, WasmHasSoftKeyboardEvents, (), {
	var input = document.getElementById('pvzp-soft-keyboard');
	var state = input && input.wasmSoftKeyboardState;
	if (!state) return 0;
	return (state.pendingChars.length + state.pendingKeys.length) > 0 ? 1 : 0;
});
#endif

using namespace Sexy;

// Map SDL_Keycode to internal KeyCode (Windows VK-compatible).
static KeyCode SDLKeyToKeyCode(SDL_Keycode theSDLKey)
{
	if (theSDLKey >= SDLK_A && theSDLKey <= SDLK_Z)
		return static_cast<KeyCode>(theSDLKey - SDLK_A + 'A');

	if (theSDLKey >= SDLK_0 && theSDLKey <= SDLK_9)
		return static_cast<KeyCode>(theSDLKey);

	switch (theSDLKey)
	{
		case SDLK_BACKSPACE:    return KEYCODE_BACK;
		case SDLK_TAB:          return KEYCODE_TAB;
		case SDLK_CLEAR:        return KEYCODE_CLEAR;
		case SDLK_RETURN:       return KEYCODE_RETURN;
		case SDLK_AC_BACK:
		case SDLK_ESCAPE:       return KEYCODE_ESCAPE;
		case SDLK_SPACE:        return KEYCODE_SPACE;
		case SDLK_DELETE:       return KEYCODE_DELETE;

		case SDLK_LEFT:         return KEYCODE_LEFT;
		case SDLK_UP:           return KEYCODE_UP;
		case SDLK_RIGHT:        return KEYCODE_RIGHT;
		case SDLK_DOWN:         return KEYCODE_DOWN;

		case SDLK_INSERT:       return KEYCODE_INSERT;
		case SDLK_HOME:         return KEYCODE_HOME;
		case SDLK_END:          return KEYCODE_END;
		case SDLK_PAGEUP:       return KEYCODE_PRIOR;
		case SDLK_PAGEDOWN:     return KEYCODE_NEXT;

		case SDLK_LSHIFT:
		case SDLK_RSHIFT:       return KEYCODE_SHIFT;
		case SDLK_LCTRL:
		case SDLK_RCTRL:        return KEYCODE_CONTROL;
		case SDLK_LALT:
		case SDLK_RALT:         return KEYCODE_MENU;
		case SDLK_PAUSE:        return KEYCODE_PAUSE;
		case SDLK_CAPSLOCK:     return KEYCODE_CAPITAL;
		case SDLK_NUMLOCKCLEAR: return KEYCODE_NUMLOCK;
		case SDLK_SCROLLLOCK:   return KEYCODE_SCROLL;

		case SDLK_KP_0:         return KEYCODE_NUMPAD0;
		case SDLK_KP_1:         return KEYCODE_NUMPAD1;
		case SDLK_KP_2:         return KEYCODE_NUMPAD2;
		case SDLK_KP_3:         return KEYCODE_NUMPAD3;
		case SDLK_KP_4:         return KEYCODE_NUMPAD4;
		case SDLK_KP_5:         return KEYCODE_NUMPAD5;
		case SDLK_KP_6:         return KEYCODE_NUMPAD6;
		case SDLK_KP_7:         return KEYCODE_NUMPAD7;
		case SDLK_KP_8:         return KEYCODE_NUMPAD8;
		case SDLK_KP_9:         return KEYCODE_NUMPAD9;
		case SDLK_KP_MULTIPLY:  return KEYCODE_MULTIPLY;
		case SDLK_KP_PLUS:      return KEYCODE_ADD;
		case SDLK_KP_MINUS:     return KEYCODE_SUBTRACT;
		case SDLK_KP_PERIOD:    return KEYCODE_DECIMAL;
		case SDLK_KP_DIVIDE:    return KEYCODE_DIVIDE;
		case SDLK_KP_ENTER:     return KEYCODE_RETURN;

		case SDLK_F1:           return KEYCODE_F1;
		case SDLK_F2:           return KEYCODE_F2;
		case SDLK_F3:           return KEYCODE_F3;
		case SDLK_F4:           return KEYCODE_F4;
		case SDLK_F5:           return KEYCODE_F5;
		case SDLK_F6:           return KEYCODE_F6;
		case SDLK_F7:           return KEYCODE_F7;
		case SDLK_F8:           return KEYCODE_F8;
		case SDLK_F9:           return KEYCODE_F9;
		case SDLK_F10:          return KEYCODE_F10;
		case SDLK_F11:          return KEYCODE_F11;
		case SDLK_F12:          return KEYCODE_F12;

		default:                return KEYCODE_UNKNOWN;
	}
}

// Synthesize a minimal ASCII char stream from keydown so legacy KeyChar hotkeys still work.
static bool SDLSynthesizeAsciiCharFromKeyDown(const SDL_KeyboardEvent& theEvent, char& theChar)
{
	theChar = 0;

	SDL_Keycode aSym = theEvent.key;
	SDL_Keymod aMods = theEvent.mod;
	const bool aHasCtrl = (aMods & SDL_KMOD_CTRL) != 0;
	const bool aHasAlt = (aMods & SDL_KMOD_ALT) != 0;
	const bool aHasGui = (aMods & SDL_KMOD_GUI) != 0;
	const bool aHasShift = (aMods & SDL_KMOD_SHIFT) != 0;
	const bool aTextInputActive = SDL_TextInputActive(gSexyAppBase->mWindow.get()); // printable chars arrive via SDL_EVENT_TEXT_INPUT then

	if (aHasAlt || aHasGui)
		return false;

	if (aSym >= SDLK_A && aSym <= SDLK_Z)
	{
		if (aHasCtrl)
		{
			theChar = static_cast<char>(aSym - SDLK_A + 1); // Ctrl+letter -> control code; SDL_EVENT_TEXT_INPUT is not guaranteed for Ctrl combos
			return true;
		}

		if (aTextInputActive)
			return false;

		theChar = static_cast<char>(aHasShift ? aSym - SDLK_A + 'A' : aSym);
		return true;
	}

	if (aHasCtrl || aTextInputActive)
		return false;

	switch (aSym)
	{
		case SDLK_KP_1: theChar = '1'; return true;
		case SDLK_KP_2: theChar = '2'; return true;
		case SDLK_KP_3: theChar = '3'; return true;
		case SDLK_KP_4: theChar = '4'; return true;
		case SDLK_KP_5: theChar = '5'; return true;
		case SDLK_KP_6: theChar = '6'; return true;
		case SDLK_KP_7: theChar = '7'; return true;
		case SDLK_KP_8: theChar = '8'; return true;
		case SDLK_KP_9: theChar = '9'; return true;
		case SDLK_KP_0: theChar = '0'; return true;
		case SDLK_KP_PLUS: theChar = '+'; return true;
		case SDLK_KP_MINUS: theChar = '-'; return true;
		case SDLK_KP_MULTIPLY: theChar = '*'; return true;
		case SDLK_KP_DIVIDE: theChar = '/'; return true;
		case SDLK_KP_PERIOD: theChar = '.'; return true;
		case SDLK_KP_EQUALS: theChar = '='; return true;
		case SDLK_1: theChar = aHasShift ? '!' : '1'; return true;
		case SDLK_2: theChar = aHasShift ? '@' : '2'; return true;
		case SDLK_3: theChar = aHasShift ? '#' : '3'; return true;
		case SDLK_4: theChar = aHasShift ? '$' : '4'; return true;
		case SDLK_5: theChar = aHasShift ? '%' : '5'; return true;
		case SDLK_6: theChar = aHasShift ? '^' : '6'; return true;
		case SDLK_7: theChar = aHasShift ? '&' : '7'; return true;
		case SDLK_8: theChar = aHasShift ? '*' : '8'; return true;
		case SDLK_9: theChar = aHasShift ? '(' : '9'; return true;
		case SDLK_0: theChar = aHasShift ? ')' : '0'; return true;
		case SDLK_MINUS: theChar = aHasShift ? '_' : '-'; return true;
		case SDLK_EQUALS: theChar = aHasShift ? '+' : '='; return true;
		case SDLK_LEFTBRACKET: theChar = aHasShift ? '{' : '['; return true;
		case SDLK_RIGHTBRACKET: theChar = aHasShift ? '}' : ']'; return true;
		case SDLK_BACKSLASH: theChar = aHasShift ? '|' : '\\'; return true;
		case SDLK_SEMICOLON: theChar = aHasShift ? ':' : ';'; return true;
		case SDLK_APOSTROPHE: theChar = aHasShift ? '"' : '\''; return true;
		case SDLK_COMMA: theChar = aHasShift ? '<' : ','; return true;
		case SDLK_PERIOD: theChar = aHasShift ? '>' : '.'; return true;
		case SDLK_SLASH: theChar = aHasShift ? '?' : '/'; return true;
		case SDLK_GRAVE: theChar = aHasShift ? '~' : '`'; return true;
		case SDLK_SPACE: theChar = ' '; return true;
		default: return false;
	}
}

void SexyAppBase::InitInput()
{
	SDL_Init(SDL_INIT_EVENTS);
}

static void RecordDemoMousePosition(SexyAppBase* theApp, int theX, int theY)
{
	// stream coords are unsigned 12-bit; wrap so out-of-bounds clicks stay out of bounds
	theX &= 4095;
	theY &= 4095;

	int aDiffX = theX - theApp->mLastDemoMouseX;
	int aDiffY = theY - theApp->mLastDemoMouseY;

	if ((abs(aDiffX) < 32) && (abs(aDiffY) < 32))
	{
		if ((aDiffX != 0) || (aDiffY != 0))
		{
			theApp->WriteDemoTimingBlock();
			theApp->mDemoBuffer.WriteNumBits(1, 1);
			theApp->mDemoBuffer.WriteNumBits(0, 1);
			theApp->mDemoBuffer.WriteNumBits(aDiffX, 6);
			theApp->mDemoBuffer.WriteNumBits(aDiffY, 6);
		}
	}
	else
	{
		theApp->WriteDemoTimingBlock();
		theApp->mDemoBuffer.WriteNumBits(0, 1);
		theApp->mDemoBuffer.WriteNumBits(DEMO_MOUSE_POSITION, 5);
		theApp->mDemoBuffer.WriteNumBits(theX, 12);
		theApp->mDemoBuffer.WriteNumBits(theY, 12);
	}

	theApp->mLastDemoMouseX = theX;
	theApp->mLastDemoMouseY = theY;
}

// Records input events into the demo stream, mirroring the formats read by ProcessDemo
static void RecordDemoEvent(SexyAppBase* theApp, const SDL_Event& theEvent)
{
	switch (theEvent.type)
	{
		case SDL_EVENT_WILL_ENTER_BACKGROUND:
		case SDL_EVENT_DID_ENTER_FOREGROUND:
			theApp->WriteDemoTimingBlock();
			theApp->mDemoBuffer.WriteNumBits(0, 1);
			theApp->mDemoBuffer.WriteNumBits(DEMO_SIZE, 5);
			theApp->mDemoBuffer.WriteBoolean(theEvent.type == SDL_EVENT_WILL_ENTER_BACKGROUND);
			break;

		case SDL_EVENT_WINDOW_MINIMIZED:
		case SDL_EVENT_WINDOW_RESTORED:
			theApp->WriteDemoTimingBlock();
			theApp->mDemoBuffer.WriteNumBits(0, 1);
			theApp->mDemoBuffer.WriteNumBits(DEMO_SIZE, 5);
			theApp->mDemoBuffer.WriteBoolean(theEvent.type == SDL_EVENT_WINDOW_MINIMIZED);
			break;

		case SDL_EVENT_WINDOW_FOCUS_GAINED:
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			theApp->WriteDemoTimingBlock();
			theApp->mDemoBuffer.WriteNumBits(0, 1);
			theApp->mDemoBuffer.WriteNumBits(DEMO_ACTIVATE_APP, 5);
			theApp->mDemoBuffer.WriteNumBits(theEvent.type == SDL_EVENT_WINDOW_FOCUS_GAINED ? 1 : 0, 1);
			break;

		case SDL_EVENT_WINDOW_MOUSE_ENTER:
		case SDL_EVENT_WINDOW_MOUSE_LEAVE:
		{
			bool aMouseIn = theEvent.type == SDL_EVENT_WINDOW_MOUSE_ENTER;
			if (theApp->mMouseIn != aMouseIn)
			{
				theApp->WriteDemoTimingBlock();
				theApp->mDemoBuffer.WriteNumBits(0, 1);
				theApp->mDemoBuffer.WriteNumBits(aMouseIn ? DEMO_MOUSE_ENTER : DEMO_MOUSE_EXIT, 5);
			}
			break;
		}

		case SDL_EVENT_MOUSE_MOTION:
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
		{
			int x = static_cast<int>((theEvent.type == SDL_EVENT_MOUSE_MOTION) ? theEvent.motion.x : theEvent.button.x);
			int y = static_cast<int>((theEvent.type == SDL_EVENT_MOUSE_MOTION) ? theEvent.motion.y : theEvent.button.y);
			theApp->mWidgetManager->RemapMouse(x, y);

			RecordDemoMousePosition(theApp, x, y);

			if (theEvent.type != SDL_EVENT_MOUSE_MOTION)
			{
				bool down = theEvent.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
				int aBtnNum =
					(theEvent.button.button == SDL_BUTTON_LEFT) ? 1 :
					(theEvent.button.button == SDL_BUTTON_RIGHT) ? -1 :
					3;
				if (down && theEvent.button.clicks == 2)
					aBtnNum = (theEvent.button.button == SDL_BUTTON_LEFT) ? 2 : -2;

				theApp->WriteDemoTimingBlock();
				theApp->mDemoBuffer.WriteNumBits(1, 1);
				theApp->mDemoBuffer.WriteNumBits(1, 1);
				theApp->mDemoBuffer.WriteNumBits(down ? 1 : 0, 1);
				theApp->mDemoBuffer.WriteNumBits(aBtnNum, 3);
			}

			if (!theApp->mMouseIn)
			{
				theApp->WriteDemoTimingBlock();
				theApp->mDemoBuffer.WriteNumBits(0, 1);
				theApp->mDemoBuffer.WriteNumBits(DEMO_MOUSE_ENTER, 5);
			}
			break;
		}

		case SDL_EVENT_MOUSE_WHEEL:
			theApp->WriteDemoTimingBlock();
			theApp->mDemoBuffer.WriteNumBits(0, 1);
			theApp->mDemoBuffer.WriteNumBits(DEMO_MOUSE_WHEEL, 5);
			theApp->mDemoBuffer.WriteNumBits(std::clamp(theEvent.wheel.integer_y, -128, 127), 8);
			break;

		case SDL_EVENT_KEY_DOWN:
		{
			if (theApp->mAllowAltEnter &&
				!theEvent.key.repeat &&
				(theEvent.key.key == SDLK_RETURN || theEvent.key.key == SDLK_KP_ENTER) &&
				(theEvent.key.mod & SDL_KMOD_ALT))
				break; // screen-mode toggle, not delivered to the widget manager

			theApp->WriteDemoTimingBlock();
			theApp->mDemoBuffer.WriteNumBits(0, 1);
			theApp->mDemoBuffer.WriteNumBits(DEMO_KEY_DOWN, 5);
			theApp->mDemoBuffer.WriteNumBits(static_cast<int>(SDLKeyToKeyCode(theEvent.key.key)), 8);

			char aChar = 0;
			if (SDLSynthesizeAsciiCharFromKeyDown(theEvent.key, aChar))
			{
				theApp->WriteDemoTimingBlock();
				theApp->mDemoBuffer.WriteNumBits(0, 1);
				theApp->mDemoBuffer.WriteNumBits(DEMO_KEY_CHAR, 5);
				theApp->mDemoBuffer.WriteNumBits(0, 1);
				theApp->mDemoBuffer.WriteNumBits(aChar, 8);
			}
			break;
		}

		case SDL_EVENT_KEY_UP:
			theApp->WriteDemoTimingBlock();
			theApp->mDemoBuffer.WriteNumBits(0, 1);
			theApp->mDemoBuffer.WriteNumBits(DEMO_KEY_UP, 5);
			theApp->mDemoBuffer.WriteNumBits(static_cast<int>(SDLKeyToKeyCode(theEvent.key.key)), 8);
			break;

		case SDL_EVENT_TEXT_INPUT:
			if (theEvent.text.text[0] != 0) // delivered via KeyText, so record the whole UTF-8 string
			{
				theApp->WriteDemoTimingBlock();
				theApp->mDemoBuffer.WriteNumBits(0, 1);
				theApp->mDemoBuffer.WriteNumBits(DEMO_KEY_TEXT, 5);
				theApp->mDemoBuffer.WriteString(theEvent.text.text);
			}
			break;
	}
}

bool SexyAppBase::StartTextInput([[maybe_unused]] std::string& theInput)
{
	SDL_StartTextInput(mWindow.get());

#ifdef __EMSCRIPTEN__
	WasmStartSoftKeyboard();
#endif

	return false;
}

void SexyAppBase::StopTextInput()
{
	SDL_StopTextInput(mWindow.get());

#ifdef __EMSCRIPTEN__
	WasmStopSoftKeyboard();
#endif
}

void SexyAppBase::SetTextInputRect(const Rect& theRect)
{
	const Rect& aLogical = mWidgetManager->mMouseDestRect;
	const Rect& aPresent = mWidgetManager->mMouseSourceRect; // presentation/window coordinates, inverse of RemapMouse
	if (aLogical.mWidth <= 0 || aLogical.mHeight <= 0)
		return;

	SDL_Rect aRect;
	aRect.x = (theRect.mX - aLogical.mX) * aPresent.mWidth / aLogical.mWidth + aPresent.mX;
	aRect.y = (theRect.mY - aLogical.mY) * aPresent.mHeight / aLogical.mHeight + aPresent.mY;
	aRect.w = theRect.mWidth * aPresent.mWidth / aLogical.mWidth;
	aRect.h = theRect.mHeight * aPresent.mHeight / aLogical.mHeight;
	SDL_SetTextInputArea(mWindow.get(), &aRect, 0);
}

// Touch screens: SDL turns the first finger into a mouse. Where two fingers zoom, a new touch is held back for a moment,
// because it would otherwise plant or dig when it is only the first finger of a pinch.
static constexpr uint64_t TOUCH_HOLD_MS = 80;
static constexpr float TOUCH_HOLD_DISTANCE = 0.02f;	// of the window width

struct TouchState
{
	std::map<SDL_FingerID, SDL_FPoint> mFingers;	// 0 to 1 across the window
	SDL_Event mHeld;
	bool mHolding = false;
	bool mPressed = false;	// a press has been passed on and not yet released
	bool mPinching = false;	// until all fingers are up
	float mDistance = 0.0f;
	float mCenterX = 0.0f;
	float mCenterY = 0.0f;
};
static TouchState gTouch;

void SexyAppBase::DispatchMouse(const SDL_Event& event)
{
	switch (event.type)
	{
case SDL_EVENT_MOUSE_MOTION:
{
	if (!mMouseIn)
		mMouseIn = true;

	int x = static_cast<int>(event.motion.x);
	int y = static_cast<int>(event.motion.y);
	mWidgetManager->RemapMouse(x, y);

	mLastUserInputTick = mLastTimerTime;

	mWidgetManager->MouseMove(x, y);
	break;
}

case SDL_EVENT_MOUSE_BUTTON_DOWN:
{
	if (!mMouseIn)
		mMouseIn = true;

	int x = static_cast<int>(event.button.x);
	int y = static_cast<int>(event.button.y);
	mWidgetManager->RemapMouse(x, y);

	mLastUserInputTick = mLastTimerTime;

	mWidgetManager->MouseMove(x, y);
	int btn =
		(event.button.button == SDL_BUTTON_LEFT) ? 1 :
		(event.button.button == SDL_BUTTON_RIGHT) ? -1 :
		3;
	if (event.button.clicks == 2)
		btn = (event.button.button == SDL_BUTTON_LEFT) ? 2 : -2;

	mWidgetManager->MouseDown(x, y, btn);
	break;
}

case SDL_EVENT_MOUSE_BUTTON_UP:
{
	if (!mMouseIn)
		mMouseIn = true;

	int x = static_cast<int>(event.button.x);
	int y = static_cast<int>(event.button.y);
	mWidgetManager->RemapMouse(x, y);

	mLastUserInputTick = mLastTimerTime;

	mWidgetManager->MouseMove(x, y);
	int btn =
		(event.button.button == SDL_BUTTON_LEFT) ? 1 :
		(event.button.button == SDL_BUTTON_RIGHT) ? -1 :
		3;

	mWidgetManager->MouseUp(x, y, btn);
	break;
}
	}
}

void SexyAppBase::FlushHeldTouch()
{
	if (!gTouch.mHolding)
		return;
	gTouch.mHolding = false;
	gTouch.mPressed = true;
	DispatchMouse(gTouch.mHeld);
}

bool SexyAppBase::HandleTouch(const SDL_Event& theEvent)
{
	int aWidth = 1, aHeight = 1;
	auto aMeasure = [&](float& theDistance, float& theCenterX, float& theCenterY)
	{
		SDL_GetWindowSize(mWindow.get(), &aWidth, &aHeight);
		const SDL_FPoint& a = gTouch.mFingers.begin()->second;
		const SDL_FPoint& b = std::next(gTouch.mFingers.begin())->second;
		theDistance = std::max(std::hypot((a.x - b.x) * aWidth, (a.y - b.y) * aHeight), 1.0f);
		int aX = static_cast<int>((a.x + b.x) * 0.5f * aWidth), aY = static_cast<int>((a.y + b.y) * 0.5f * aHeight);
		mWidgetManager->RemapMouse(aX, aY);
		theCenterX = static_cast<float>(aX);
		theCenterY = static_cast<float>(aY);
	};

	switch (theEvent.type)
	{
	case SDL_EVENT_FINGER_DOWN:
		gTouch.mFingers[theEvent.tfinger.fingerID] = { theEvent.tfinger.x, theEvent.tfinger.y };
		if (gTouch.mFingers.size() == 2 && WantsPinch())
		{
			gTouch.mHolding = false;
			if (gTouch.mPressed)	// too late to take the press back; let go of it outside of everything
			{
				gTouch.mPressed = false;
				mWidgetManager->MouseMove(-1, -1);
				mWidgetManager->MouseUp(-1, -1, 1);
			}
			gTouch.mPinching = true;
		}
		if (gTouch.mFingers.size() == 2)
			aMeasure(gTouch.mDistance, gTouch.mCenterX, gTouch.mCenterY);
		return true;

	case SDL_EVENT_FINGER_MOTION:
	{
		const auto anItr = gTouch.mFingers.find(theEvent.tfinger.fingerID);
		if (anItr == gTouch.mFingers.end())
			return true;
		anItr->second = { theEvent.tfinger.x, theEvent.tfinger.y };
		if (gTouch.mPinching && gTouch.mFingers.size() == 2)
		{
			float aDistance, aCenterX, aCenterY;
			aMeasure(aDistance, aCenterX, aCenterY);
			if (WantsPinch())
				Pinch(aDistance / gTouch.mDistance, gTouch.mCenterX, gTouch.mCenterY, aCenterX, aCenterY);
			gTouch.mDistance = aDistance;
			gTouch.mCenterX = aCenterX;
			gTouch.mCenterY = aCenterY;
		}
		return true;
	}

	case SDL_EVENT_FINGER_UP:
	case SDL_EVENT_FINGER_CANCELED:
		gTouch.mFingers.erase(theEvent.tfinger.fingerID);
		if (gTouch.mFingers.size() == 2)
			aMeasure(gTouch.mDistance, gTouch.mCenterX, gTouch.mCenterY);
		if (gTouch.mFingers.empty())
			gTouch.mPinching = false;
		return true;

	case SDL_EVENT_MOUSE_MOTION:
		if (theEvent.motion.which != SDL_TOUCH_MOUSEID)
			return false;
		mTouchInput = true;
		if (gTouch.mPinching)
			return true;
		if (gTouch.mHolding)
		{
			SDL_GetWindowSize(mWindow.get(), &aWidth, &aHeight);
			if (std::hypot(theEvent.motion.x - gTouch.mHeld.button.x, theEvent.motion.y - gTouch.mHeld.button.y) < TOUCH_HOLD_DISTANCE * aWidth)
				return true;
			FlushHeldTouch();
		}
		DispatchMouse(theEvent);
		return true;

	case SDL_EVENT_MOUSE_BUTTON_DOWN:
		if (theEvent.button.which != SDL_TOUCH_MOUSEID)
			return false;
		mTouchInput = true;
		if (gTouch.mPinching)
			return true;
		gTouch.mHeld = theEvent;
		gTouch.mHolding = true;
		if (!WantsPinch())
			FlushHeldTouch();
		return true;

	case SDL_EVENT_MOUSE_BUTTON_UP:
		if (theEvent.button.which != SDL_TOUCH_MOUSEID)
			return false;
		if (gTouch.mPinching)
			return true;
		FlushHeldTouch();	// a short tap
		gTouch.mPressed = false;
		DispatchMouse(theEvent);
		return true;
	}
	return false;
}

bool SexyAppBase::ProcessDeferredMessages()
{
	if (gTouch.mHolding && SDL_GetTicks() - gTouch.mHeld.button.timestamp / 1000000 >= TOUCH_HOLD_MS)
		FlushHeldTouch();

#ifdef __EMSCRIPTEN__
	if (!mPlayingDemoBuffer)
	{
		int aPendingKey = WasmPopSoftKeyboardKey();
		if (aPendingKey != 0)
		{
			if ((mRecordingDemoBuffer) && (!mShutdown))
			{
				WriteDemoTimingBlock();
				mDemoBuffer.WriteNumBits(0, 1);
				mDemoBuffer.WriteNumBits(DEMO_KEY_DOWN, 5);
				mDemoBuffer.WriteNumBits(aPendingKey, 8);
			}
			mLastUserInputTick = mLastTimerTime;
			mWidgetManager->KeyDown(static_cast<KeyCode>(aPendingKey));
			return WasmHasSoftKeyboardEvents() || SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
		}

		int aPendingChar = WasmPopSoftKeyboardChar();
		if (aPendingChar != 0)
		{
			std::string aPendingText;
			do
			{
				aPendingText += static_cast<char>(aPendingChar);
				aPendingChar = WasmPopSoftKeyboardChar();
			}
			while (aPendingChar != 0);

			if ((mRecordingDemoBuffer) && (!mShutdown))
			{
				WriteDemoTimingBlock();
				mDemoBuffer.WriteNumBits(0, 1);
				mDemoBuffer.WriteNumBits(DEMO_KEY_TEXT, 5);
				mDemoBuffer.WriteString(aPendingText);
			}
			mLastUserInputTick = mLastTimerTime;
			mWidgetManager->KeyText(aPendingText);
			return WasmHasSoftKeyboardEvents() || SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
		}
	}
	else
	{
		while (WasmPopSoftKeyboardKey() != 0) {} // discard queued soft-keyboard input during playback
		while (WasmPopSoftKeyboardChar() != 0) {}
	}
#endif

	SDL_Event event;
	if (SDL_PollEvent(&event))
	{
		if ((mRecordingDemoBuffer) && (!mShutdown))
			RecordDemoEvent(this, event);

		if (mPlayingDemoBuffer)
		{
			// Input is replayed from the demo stream; only viewer-side window and playback controls are handled
			switch (event.type)
			{
				case SDL_EVENT_QUIT:
				case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
					CloseRequestAsync();
					break;

				case SDL_EVENT_WINDOW_RESIZED:
				case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
					mGLInterface->UpdateViewport();
					mWidgetManager->Resize(mScreenBounds, mGLInterface->mPresentationRect);
					mWidgetManager->MarkAllDirty();
					mHasPendingDraw = true;
					break;

				case SDL_EVENT_WINDOW_EXPOSED:
				case SDL_EVENT_WINDOW_RESTORED:
					mWidgetManager->MarkAllDirty();
					mHasPendingDraw = true;
					break;

				case SDL_EVENT_KEY_DOWN:
					if (mAllowAltEnter &&
						!event.key.repeat &&
						(event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER) &&
						(event.key.mod & SDL_KMOD_ALT))
					{
						mIsWindowed = IsFullscreen();
						SetFullscreen(!mIsWindowed);
						mHasPendingDraw = true;
						break;
					}
					if (event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI | SDL_KMOD_ALT))
						break;

					if (event.key.key == SDLK_PERIOD || event.key.key == SDLK_KP_PERIOD || event.key.key == SDLK_RIGHT)
					{
						if (mDemoPlayPaused)
						{
							mDemoStepCountdown = std::min(mDemoStepCountdown + 1, 100);
							mHasPendingDraw = true;
						}
						break;
					}
					if (!event.key.repeat)
					{
						switch (event.key.key)
						{
							case SDLK_SPACE:
								SetDemoPlayPaused(!mDemoPlayPaused);
								break;
							case SDLK_LEFTBRACKET:
							case SDLK_MINUS:
							case SDLK_KP_MINUS:
								if (mDemoPlaySpeed == 0.0)
									SetDemoPlaySpeed(1.0);
								else if (const double aSpeed = mDemoPlaySpeed * 0.5; aSpeed > 0.0)
									SetDemoPlaySpeed(aSpeed);
								break;
							case SDLK_RIGHTBRACKET:
							case SDLK_EQUALS:
							case SDLK_PLUS:
							case SDLK_KP_PLUS:
								if (const double aSpeed = mDemoPlaySpeed * 2.0; mDemoPlaySpeed > 0.0 && std::isfinite(aSpeed))
									SetDemoPlaySpeed(aSpeed);
								break;
							case SDLK_0:
							case SDLK_KP_0:
								SetDemoPlaySpeed(mDemoPlaySpeed == 0.0 ? 1.0 : 0.0);
								break;
						}
					}
					break;
			}

			return SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
		}

		if (HandleTouch(event))
			return SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);

		switch(event.type)
		{
			case SDL_EVENT_QUIT:
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				CloseRequestAsync();
				break;

			case SDL_EVENT_WILL_ENTER_BACKGROUND:
				mMinimized = true;
				RehupFocus();
				break;

			case SDL_EVENT_DID_ENTER_FOREGROUND:
				mMinimized = false;
				RehupFocus();
				mWidgetManager->MarkAllDirty();
				break;

			case SDL_EVENT_WINDOW_RESIZED:
			case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
				mGLInterface->UpdateViewport();
				mWidgetManager->Resize(mScreenBounds, mGLInterface->mPresentationRect);
				mWidgetManager->MarkAllDirty();
				break;

			case SDL_EVENT_WINDOW_MINIMIZED:
				mMinimized = true;
				RehupFocus();
				break;

			case SDL_EVENT_WINDOW_RESTORED:
				mMinimized = false;
				RehupFocus();
				mWidgetManager->MarkAllDirty();
				break;

			case SDL_EVENT_WINDOW_FOCUS_GAINED:
			case SDL_EVENT_WINDOW_FOCUS_LOST:
				mActive = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
				RehupFocus();
				break;

			case SDL_EVENT_WINDOW_MOUSE_ENTER:
				if (!mMouseIn)
				{
					float x, y;
					SDL_GetMouseState(&x, &y);
					int aX = static_cast<int>(x), aY = static_cast<int>(y);
					mWidgetManager->RemapMouse(aX, aY);
					mMouseIn = true;
					mWidgetManager->MouseMove(aX, aY);
					EnforceCursor();
				}
				break;

			case SDL_EVENT_WINDOW_MOUSE_LEAVE:
				if (mMouseIn)
				{
					mWidgetManager->MouseExit(mWidgetManager->mLastMouseX, mWidgetManager->mLastMouseY);
					mMouseIn = false;
					EnforceCursor();
				}
				break;

			case SDL_EVENT_MOUSE_WHEEL:
				mLastUserInputTick = mLastTimerTime;
				mWidgetManager->MouseWheel(event.wheel.integer_y);
				break;

			case SDL_EVENT_MOUSE_MOTION:
			case SDL_EVENT_MOUSE_BUTTON_DOWN:
			case SDL_EVENT_MOUSE_BUTTON_UP:
				mTouchInput = false;
				DispatchMouse(event);
				break;

			case SDL_EVENT_KEY_DOWN:
			{
				mLastUserInputTick = mLastTimerTime;

				if (mAllowAltEnter &&
					!event.key.repeat &&
					(event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER) &&
					(event.key.mod & SDL_KMOD_ALT))
				{
					SwitchScreenMode(IsFullscreen());
					break;
				}

				mWidgetManager->KeyDown(SDLKeyToKeyCode(event.key.key));

				char aSynthesizedChar = 0;
				if (SDLSynthesizeAsciiCharFromKeyDown(event.key, aSynthesizedChar))
					mWidgetManager->KeyChar(aSynthesizedChar);

				break;
			}

			case SDL_EVENT_KEY_UP:
				mLastUserInputTick = mLastTimerTime;
				mWidgetManager->KeyUp(SDLKeyToKeyCode(event.key.key));
				break;

			case SDL_EVENT_TEXT_INPUT:
				mLastUserInputTick = mLastTimerTime;
				mWidgetManager->KeyText(std::string_view(event.text.text));
				break;
		}
	}

	return SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
}
