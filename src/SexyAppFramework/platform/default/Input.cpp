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
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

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

static constexpr float kStickDeadzone = 0.25f;
static constexpr float kStickActivate = 0.5f;
static constexpr float kCursorMinSpeed = 140.0f;
static constexpr float kCursorMaxSpeed = 760.0f;
static constexpr float kDPadMagnitude = 0.75f;
static constexpr float kPrecisionScale = 0.35f;
static constexpr Sint16 kTriggerPressThreshold = 16384;
static constexpr Sint16 kTriggerReleaseThreshold = 8192;
static constexpr Sint16 kPrecisionThreshold = 16384;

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

static bool IsCursorToggleShortcut(const SDL_KeyboardEvent& theEvent)
{
	return !theEvent.repeat && theEvent.key == SDLK_C &&
		(theEvent.mod & SDL_KMOD_ALT) && !(theEvent.mod & SDL_KMOD_CTRL);
}

static bool IsAltEnterShortcut(SexyAppBase* theApp, const SDL_KeyboardEvent& theEvent)
{
	return theApp->mAllowAltEnter && !theEvent.repeat &&
		(theEvent.key == SDLK_RETURN || theEvent.key == SDLK_KP_ENTER) &&
		(theEvent.mod & SDL_KMOD_ALT);
}

static void WriteDemoMouseEnter(SexyAppBase* theApp)
{
	if (!theApp->mMouseIn)
	{
		theApp->WriteDemoTimingBlock();
		theApp->mDemoBuffer.WriteNumBits(0, 1);
		theApp->mDemoBuffer.WriteNumBits(DEMO_MOUSE_ENTER, 5);
	}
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

static void DispatchMouseMove(SexyAppBase* theApp, int theX, int theY)
{
	if (theApp->mRecordingDemoBuffer && !theApp->mShutdown)
	{
		RecordDemoMousePosition(theApp, theX, theY);
		WriteDemoMouseEnter(theApp);
	}
	theApp->mMouseIn = true;
	theApp->mLastUserInputTick = theApp->mLastTimerTime;
	theApp->mWidgetManager->MouseMove(theX, theY);
}

static void RecordDemoMouseButton(SexyAppBase* theApp, int theX, int theY, int theBtn, bool theDown)
{
	RecordDemoMousePosition(theApp, theX, theY);
	theApp->WriteDemoTimingBlock();
	theApp->mDemoBuffer.WriteNumBits(1, 1);
	theApp->mDemoBuffer.WriteNumBits(1, 1);
	theApp->mDemoBuffer.WriteNumBits(theDown ? 1 : 0, 1);
	theApp->mDemoBuffer.WriteNumBits(theBtn, 3);
}

static void ReleaseMouseButton(SexyAppBase* theApp, int theX, int theY, int theBtn)
{
	if (theApp->mRecordingDemoBuffer && !theApp->mShutdown)
		RecordDemoMouseButton(theApp, theX, theY, theBtn, false);
	theApp->mWidgetManager->MouseUp(theX, theY, theBtn);
}

static void DispatchMouseButton(SexyAppBase* theApp, int theX, int theY, int theBtn, bool theDown)
{
	if (theApp->mRecordingDemoBuffer && !theApp->mShutdown)
	{
		RecordDemoMouseButton(theApp, theX, theY, theBtn, theDown);
		WriteDemoMouseEnter(theApp);
	}
	theApp->mMouseIn = true;
	theApp->mLastUserInputTick = theApp->mLastTimerTime;
	theApp->mWidgetManager->MouseMove(theX, theY);
	if (theDown)
		theApp->mWidgetManager->MouseDown(theX, theY, theBtn);
	else
		theApp->mWidgetManager->MouseUp(theX, theY, theBtn);
}

static void DispatchMouseWheel(SexyAppBase* theApp, int theDelta)
{
	if (theApp->mRecordingDemoBuffer && !theApp->mShutdown)
	{
		theApp->WriteDemoTimingBlock();
		theApp->mDemoBuffer.WriteNumBits(0, 1);
		theApp->mDemoBuffer.WriteNumBits(DEMO_MOUSE_WHEEL, 5);
		theApp->mDemoBuffer.WriteNumBits(std::clamp(theDelta, -128, 127), 8);
	}
	theApp->mLastUserInputTick = theApp->mLastTimerTime;
	theApp->mWidgetManager->MouseWheel(theDelta);
}

static void DispatchKey(SexyAppBase* theApp, KeyCode theKey, bool theDown)
{
	if (theApp->mRecordingDemoBuffer && !theApp->mShutdown)
	{
		theApp->WriteDemoTimingBlock();
		theApp->mDemoBuffer.WriteNumBits(0, 1);
		theApp->mDemoBuffer.WriteNumBits(theDown ? DEMO_KEY_DOWN : DEMO_KEY_UP, 5);
		theApp->mDemoBuffer.WriteNumBits(static_cast<int>(theKey), 8);
	}
	theApp->mLastUserInputTick = theApp->mLastTimerTime;
	if (theDown)
		theApp->mWidgetManager->KeyDown(theKey);
	else
		theApp->mWidgetManager->KeyUp(theKey);
}

static void DispatchKeyChar(SexyAppBase* theApp, char theChar)
{
	if (theApp->mRecordingDemoBuffer && !theApp->mShutdown)
	{
		theApp->WriteDemoTimingBlock();
		theApp->mDemoBuffer.WriteNumBits(0, 1);
		theApp->mDemoBuffer.WriteNumBits(DEMO_KEY_CHAR, 5);
		theApp->mDemoBuffer.WriteNumBits(0, 1);
		theApp->mDemoBuffer.WriteNumBits(theChar, 8);
	}
	theApp->mWidgetManager->KeyChar(theChar);
}

static void DispatchKeyText(SexyAppBase* theApp, const std::string& theText)
{
	if (theText.empty())
		return;
	if (theApp->mRecordingDemoBuffer && !theApp->mShutdown)
	{
		theApp->WriteDemoTimingBlock();
		theApp->mDemoBuffer.WriteNumBits(0, 1);
		theApp->mDemoBuffer.WriteNumBits(DEMO_KEY_TEXT, 5);
		theApp->mDemoBuffer.WriteString(theText);
	}
	theApp->mLastUserInputTick = theApp->mLastTimerTime;
	theApp->mWidgetManager->KeyText(theText);
}

// Window/lifecycle events are recorded ahead of dispatch; widget input is recorded by Dispatch* above.
static void RecordDemoWindowEvent(SexyAppBase* theApp, const SDL_Event& theEvent)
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
			const bool aMouseIn = theEvent.type == SDL_EVENT_WINDOW_MOUSE_ENTER;
			if (theApp->mMouseIn != aMouseIn)
			{
				theApp->WriteDemoTimingBlock();
				theApp->mDemoBuffer.WriteNumBits(0, 1);
				theApp->mDemoBuffer.WriteNumBits(aMouseIn ? DEMO_MOUSE_ENTER : DEMO_MOUSE_EXIT, 5);
			}
			break;
		}
	}
}

class Gamepad
{
public:
	static constexpr uint8_t SOURCE_SOUTH = 1 << 0;
	static constexpr uint8_t SOURCE_TRIGGER = 1 << 1;
	static constexpr uint8_t SOURCE_EAST = 1 << 0;
	static constexpr uint8_t SOURCE_WEST = 1 << 1;

	std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)> mPad{nullptr, &SDL_CloseGamepad};
	SDL_JoystickID mId = 0;
	uint8_t mLeftSources = 0;
	uint8_t mRightSources = 0;
	uint64_t mLastMoveTickNS = 0;

	void OpenFirst()
	{
		int aCount = 0;
		SDL_JoystickID* aPads = SDL_GetGamepads(&aCount);
		if (aPads != nullptr)
		{
			for (int i = 0; i < aCount && !mPad; ++i)
				Open(aPads[i]);
			SDL_free(aPads);
		}
	}

	void Close()
	{
		mPad.reset();
		mId = 0;
		mLeftSources = 0;
		mRightSources = 0;
	}

	void Reset(SexyAppBase* theApp)
	{
		const int aX = static_cast<int>(theApp->mGameCursorX);
		const int aY = static_cast<int>(theApp->mGameCursorY);
		if (std::exchange(mLeftSources, 0) != 0)
			ReleaseMouseButton(theApp, aX, aY, 1);
		if (std::exchange(mRightSources, 0) != 0)
			ReleaseMouseButton(theApp, aX, aY, -1);
		theApp->SetGamepadCursorActive(false);
	}

	void HandleEvent(SexyAppBase* theApp, const SDL_Event& theEvent)
	{
		switch (theEvent.type)
		{
			case SDL_EVENT_GAMEPAD_ADDED:
				if (!mPad)
					Open(theEvent.gdevice.which);
				break;

			case SDL_EVENT_GAMEPAD_REMOVED:
				if (mPad && theEvent.gdevice.which == mId)
				{
					Reset(theApp);
					Close();
					OpenFirst();
				}
				break;

			case SDL_EVENT_GAMEPAD_AXIS_MOTION:
				if (!mPad || theEvent.gaxis.which != mId)
					break;

				if (theEvent.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
				{
					const Sint16 aValue = theEvent.gaxis.value;
					const bool aHeld = (mLeftSources & SOURCE_TRIGGER) != 0;
					const bool aDown = aHeld ? aValue >= kTriggerReleaseThreshold : aValue > kTriggerPressThreshold;
					if (aDown != aHeld)
						SetButtonSource(theApp, mLeftSources, SOURCE_TRIGGER, 1, aDown);
					break;
				}

				if (!theApp->mGamepadCursorActive &&
					(theEvent.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || theEvent.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY))
				{
					const float aX = static_cast<float>(SDL_GetGamepadAxis(mPad.get(), SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f;
					const float aY = static_cast<float>(SDL_GetGamepadAxis(mPad.get(), SDL_GAMEPAD_AXIS_LEFTY)) / 32767.0f;
					if (std::sqrt(aX * aX + aY * aY) >= kStickActivate)
						Activate(theApp);
				}
				break;

			case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
			case SDL_EVENT_GAMEPAD_BUTTON_UP:
			{
				if (!mPad || theEvent.gbutton.which != mId)
					break;

				const bool aDown = theEvent.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
				switch (theEvent.gbutton.button)
				{
					case SDL_GAMEPAD_BUTTON_SOUTH:
						SetButtonSource(theApp, mLeftSources, SOURCE_SOUTH, 1, aDown);
						break;
					case SDL_GAMEPAD_BUTTON_EAST:
						SetButtonSource(theApp, mRightSources, SOURCE_EAST, -1, aDown);
						break;
					case SDL_GAMEPAD_BUTTON_WEST:
						SetButtonSource(theApp, mRightSources, SOURCE_WEST, -1, aDown);
						break;
					case SDL_GAMEPAD_BUTTON_DPAD_UP:
					case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
					case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
					case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
						if (aDown)
							Activate(theApp);
						break;
					case SDL_GAMEPAD_BUTTON_START:
					case SDL_GAMEPAD_BUTTON_BACK:
						if (!aDown || theApp->mHasFocus)
							DispatchKey(theApp, KEYCODE_ESCAPE, aDown);
						break;
					case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
					case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
						if (aDown && theApp->mHasFocus)
							DispatchMouseWheel(theApp, theEvent.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ? 1 : -1);
						break;
					default:
						break;
				}
				break;
			}
		}
	}

	void Update(SexyAppBase* theApp)
	{
		if (!mPad || !theApp->mGamepadCursorActive || !theApp->mHasFocus || theApp->mPlayingDemoBuffer)
			return;

		const uint64_t aNow = SDL_GetTicksNS();
		const float aDt = std::min(static_cast<float>(aNow - mLastMoveTickNS) * 1e-9f, 0.05f);
		mLastMoveTickNS = aNow;
		if (aDt <= 0.0f)
			return;

		SDL_Gamepad* aPad = mPad.get();
		const float aStickX = static_cast<float>(SDL_GetGamepadAxis(aPad, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f;
		const float aStickY = static_cast<float>(SDL_GetGamepadAxis(aPad, SDL_GAMEPAD_AXIS_LEFTY)) / 32767.0f;
		float aDirX = 0.0f, aDirY = 0.0f, aMag = 0.0f;
		const float aRawMag = std::sqrt(aStickX * aStickX + aStickY * aStickY);
		if (aRawMag >= kStickDeadzone)
		{
			aDirX = aStickX / aRawMag;
			aDirY = aStickY / aRawMag;
			aMag = std::min(1.0f, (aRawMag - kStickDeadzone) / (1.0f - kStickDeadzone));
		}

		const float aDPadX = static_cast<float>(SDL_GetGamepadButton(aPad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
			static_cast<float>(SDL_GetGamepadButton(aPad, SDL_GAMEPAD_BUTTON_DPAD_LEFT));
		const float aDPadY = static_cast<float>(SDL_GetGamepadButton(aPad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) -
			static_cast<float>(SDL_GetGamepadButton(aPad, SDL_GAMEPAD_BUTTON_DPAD_UP));
		if (aDPadX != 0.0f || aDPadY != 0.0f)
		{
			constexpr float kDiag = 0.70710678f;
			const float aScale = (aDPadX != 0.0f && aDPadY != 0.0f) ? kDiag : 1.0f;
			aDirX = aDPadX * aScale;
			aDirY = aDPadY * aScale;
			aMag = kDPadMagnitude;
		}

		if (aMag <= 0.0f)
			return;

		theApp->mLastUserInputTick = theApp->mLastTimerTime;

		float aSpeed = kCursorMinSpeed + (kCursorMaxSpeed - kCursorMinSpeed) * aMag * aMag;
		if (SDL_GetGamepadAxis(aPad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kPrecisionThreshold)
			aSpeed *= kPrecisionScale;

		const float aNewX = std::clamp(theApp->mGameCursorX + aDirX * aSpeed * aDt, 0.0f, static_cast<float>(theApp->mWidth - 1));
		const float aNewY = std::clamp(theApp->mGameCursorY + aDirY * aSpeed * aDt, 0.0f, static_cast<float>(theApp->mHeight - 1));
		const int aIntX = static_cast<int>(aNewX), aIntY = static_cast<int>(aNewY);
		theApp->MoveGameCursor(aNewX, aNewY);
		if (aIntX != theApp->mWidgetManager->mLastMouseX || aIntY != theApp->mWidgetManager->mLastMouseY)
			DispatchMouseMove(theApp, aIntX, aIntY);
	}

	void Open(SDL_JoystickID theId)
	{
		mPad.reset(SDL_OpenGamepad(theId));
		mId = mPad ? SDL_GetGamepadID(mPad.get()) : 0;
	}

	void Activate(SexyAppBase* theApp)
	{
		if (!theApp->mGamepadCursorActive && theApp->mHasFocus)
		{
			mLastMoveTickNS = SDL_GetTicksNS();
			theApp->SetGamepadCursorActive(true);
		}
	}

	void SetButtonSource(SexyAppBase* theApp, uint8_t& theSources, uint8_t theSource, int theBtn, bool theDown)
	{
		if (theDown && (!theApp->mHasFocus ||
			(SDL_GetMouseState(nullptr, nullptr) & (SDL_BUTTON_LMASK | SDL_BUTTON_MMASK | SDL_BUTTON_RMASK)) != 0))
			return;

		const uint8_t aPrev = theSources;
		theSources = theDown ? static_cast<uint8_t>(theSources | theSource) : static_cast<uint8_t>(theSources & ~theSource);
		if ((aPrev != 0) == (theSources != 0))
			return;

		if (theDown)
			Activate(theApp);
		DispatchMouseButton(theApp, static_cast<int>(theApp->mGameCursorX), static_cast<int>(theApp->mGameCursorY), theBtn, theDown);
	}
};

static Gamepad gGamepad;
static struct
{
	std::optional<SDL_Scancode> mScancode;
	bool mSwallowText = false;
} gShortcutSwallow;

void SexyAppBase::InitInput()
{
	SDL_Init(SDL_INIT_EVENTS | SDL_INIT_GAMEPAD);
	mGameCursorX = mWidth * 0.5f;
	mGameCursorY = mHeight * 0.5f;
	EnforceCursor();
	gGamepad.OpenFirst();
}

void SexyAppBase::CloseInput()
{
	gGamepad.Close();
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

bool SexyAppBase::ProcessDeferredMessages()
{
	gGamepad.Update(this);

#ifdef __EMSCRIPTEN__
	if (!mPlayingDemoBuffer)
	{
		int aPendingKey = WasmPopSoftKeyboardKey();
		if (aPendingKey != 0)
		{
			DispatchKey(this, static_cast<KeyCode>(aPendingKey), true);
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

			DispatchKeyText(this, aPendingText);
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
			RecordDemoWindowEvent(this, event);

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
					if (IsAltEnterShortcut(this, event.key))
					{
						mIsWindowed = IsFullscreen();
						SetFullscreen(!mIsWindowed);
						mHasPendingDraw = true;
						break;
					}
					if (IsCursorToggleShortcut(event.key))
					{
						ToggleGameDrawnCursor();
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

		switch(event.type)
		{
			case SDL_EVENT_QUIT:
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				CloseRequestAsync();
				break;

			case SDL_EVENT_WILL_ENTER_BACKGROUND:
				mMinimized = true;
				RehupFocus();
				gShortcutSwallow = {};
				gGamepad.Reset(this);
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

			case SDL_EVENT_WINDOW_EXPOSED:
				mWidgetManager->MarkAllDirty();
				mHasPendingDraw = true;
				break;

			case SDL_EVENT_WINDOW_MINIMIZED:
				mMinimized = true;
				RehupFocus();
				gShortcutSwallow = {};
				gGamepad.Reset(this);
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
				if (!mActive)
				{
					gShortcutSwallow = {};
					gGamepad.Reset(this);
				}
				break;

			case SDL_EVENT_WINDOW_MOUSE_ENTER:
				if (!mMouseIn)
				{
					float x, y;
					SDL_GetMouseState(&x, &y);
					int aX = static_cast<int>(x), aY = static_cast<int>(y);
					mWidgetManager->RemapMouse(aX, aY);
					mMouseIn = true;
					if (!mGamepadCursorActive)
					{
						MoveGameCursor(static_cast<float>(aX), static_cast<float>(aY));
						if (IsGameCursorVisible())
							RequestCursorRedraw();
						mWidgetManager->MouseMove(aX, aY);
					}
					EnforceCursor();
				}
				break;

			case SDL_EVENT_WINDOW_MOUSE_LEAVE:
				if (mMouseIn)
				{
					mWidgetManager->MouseExit(mWidgetManager->mLastMouseX, mWidgetManager->mLastMouseY);
					mMouseIn = false;
					if (UseGameDrawnCursor())
						RequestCursorRedraw();
					EnforceCursor();
				}
				break;

			case SDL_EVENT_MOUSE_WHEEL:
				DispatchMouseWheel(this, event.wheel.integer_y);
				break;

			case SDL_EVENT_MOUSE_MOTION:
			{
				if (event.motion.xrel != 0.0f || event.motion.yrel != 0.0f)
					gGamepad.Reset(this);
				if (mGamepadCursorActive)
					break;

				int x = static_cast<int>(event.motion.x);
				int y = static_cast<int>(event.motion.y);
				mWidgetManager->RemapMouse(x, y);
				MoveGameCursor(static_cast<float>(x), static_cast<float>(y));
				DispatchMouseMove(this, x, y);
				break;
			}

			case SDL_EVENT_MOUSE_BUTTON_DOWN:
			{
				gGamepad.Reset(this);

				int x = static_cast<int>(event.button.x);
				int y = static_cast<int>(event.button.y);
				mWidgetManager->RemapMouse(x, y);
				MoveGameCursor(static_cast<float>(x), static_cast<float>(y));

				int aBtn =
					(event.button.button == SDL_BUTTON_LEFT) ? 1 :
					(event.button.button == SDL_BUTTON_RIGHT) ? -1 :
					3;
				if (event.button.clicks == 2)
					aBtn = (event.button.button == SDL_BUTTON_LEFT) ? 2 : -2;
				DispatchMouseButton(this, x, y, aBtn, true);
				break;
			}

			case SDL_EVENT_MOUSE_BUTTON_UP:
			{
				gGamepad.Reset(this);

				int x = static_cast<int>(event.button.x);
				int y = static_cast<int>(event.button.y);
				mWidgetManager->RemapMouse(x, y);
				MoveGameCursor(static_cast<float>(x), static_cast<float>(y));

				int aBtn =
					(event.button.button == SDL_BUTTON_LEFT) ? 1 :
					(event.button.button == SDL_BUTTON_RIGHT) ? -1 :
					3;
				DispatchMouseButton(this, x, y, aBtn, false);
				break;
			}

			case SDL_EVENT_KEY_DOWN:
			{
				if (event.key.scancode == gShortcutSwallow.mScancode && (event.key.mod & SDL_KMOD_ALT))
				{
					gShortcutSwallow.mSwallowText = true;
					break;
				}
				gShortcutSwallow = {};
				if (IsAltEnterShortcut(this, event.key))
				{
					SwitchScreenMode(IsFullscreen());
					break;
				}
				if (IsCursorToggleShortcut(event.key))
				{
					gShortcutSwallow = { event.key.scancode, true };
					ToggleGameDrawnCursor();
					break;
				}

				DispatchKey(this, SDLKeyToKeyCode(event.key.key), true);

				char aChar = 0;
				if (SDLSynthesizeAsciiCharFromKeyDown(event.key, aChar))
					DispatchKeyChar(this, aChar);
				break;
			}

			case SDL_EVENT_KEY_UP:
				if (event.key.scancode == gShortcutSwallow.mScancode)
				{
					gShortcutSwallow = {};
					break;
				}
				if (event.key.scancode == SDL_SCANCODE_LALT || event.key.scancode == SDL_SCANCODE_RALT)
					gShortcutSwallow = {};
				DispatchKey(this, SDLKeyToKeyCode(event.key.key), false);
				break;

			case SDL_EVENT_TEXT_INPUT:
				if (gShortcutSwallow.mSwallowText)
				{
					gShortcutSwallow.mSwallowText = false;
					break;
				}
				DispatchKeyText(this, event.text.text);
				break;

			case SDL_EVENT_GAMEPAD_ADDED:
			case SDL_EVENT_GAMEPAD_REMOVED:
			case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
			case SDL_EVENT_GAMEPAD_BUTTON_UP:
				gGamepad.HandleEvent(this, event);
				break;
		}
	}

	return SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
}
