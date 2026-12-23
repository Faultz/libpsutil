#include "../../stdafx.h"

// SDK stubs this file calls; linked only when this object is (see libpsutil.h).
#pragma comment(lib, "libScePad_stub_weak.a")
#if _SCE_TARGET_OS_ORBIS
#pragma comment(lib, "libSceVideoOut_stub_weak.a")
#endif
#include "pad.h"

#include "../resolve/resolve.h"
#include "../logger/logger.h"

#include <video_out.h>

namespace psutil
{
	namespace pad
	{
		inline uint32_t touchpad_width = 1920;
		inline uint32_t touchpad_height = 1080;

		const uint32_t GAMEPAD_BUTTONS[] =
		{
			SCE_PAD_BUTTON_CROSS,
			SCE_PAD_BUTTON_SQUARE,
			SCE_PAD_BUTTON_CIRCLE,
			SCE_PAD_BUTTON_TRIANGLE,
			SCE_PAD_BUTTON_LEFT,
			SCE_PAD_BUTTON_RIGHT,
			SCE_PAD_BUTTON_UP,
			SCE_PAD_BUTTON_DOWN,
			SCE_PAD_BUTTON_R1,
			SCE_PAD_BUTTON_R2,
			SCE_PAD_BUTTON_L1,
			SCE_PAD_BUTTON_L2,
			SCE_PAD_BUTTON_L3,
			SCE_PAD_BUTTON_R3,
			SCE_PAD_BUTTON_START,
			SCE_PAD_BUTTON_INTERCEPTED,
			SCE_PAD_BUTTON_TOUCH_PAD
			/*	SCE_PAD_BUTTON_INTERCEPTED, */
		};

		int calc_repeat_amount(float t, float t_prev, float repeat_delay, float repeat_rate)
		{
			if (t == 0.0f)
				return 1;
			if (t <= repeat_delay || repeat_rate <= 0.0f)
				return 0;
			const int count = (int)((t - repeat_delay) / repeat_rate) - (int)((t_prev - repeat_delay) / repeat_rate);
			return (count > 0) ? count : 0;
		}

		bool is_down(uint32_t button, float repeat_rate)
		{
			const float t = current_buttons[button].duration;

			if (repeat_rate == 0.0f)
				return current_buttons[button].duration > 0.0f;

			return (float)calc_repeat_amount(t, t - (1.f / 60.f), 0.f, repeat_rate) ? true : false;
		}

		bool is_pressed(uint32_t button)
		{
			return current_buttons[button].pressed;
		}

		bool is_released(uint32_t button)
		{
			return current_buttons[button].released;
		}

		math::vector2 calculateStickValue(int x, int y, float deadzone)
		{
			static const float m_recipMaxByteAsFloat = 1.0f / 255.0f;

			float valueX = static_cast<float>(x * 2 - 255) * m_recipMaxByteAsFloat;
			float valueY = static_cast<float>(y * 2 - 255) * m_recipMaxByteAsFloat;

			if (fabsf(valueX) < deadzone) valueX = 0.0f;
			if (fabsf(valueY) < deadzone) valueY = 0.0f;

			return math::vector2(valueX, valueY);
		}

		void updateTouchpadValues(ScePadData* padData)
		{
			uint32_t full_width = touchpad_width;
			uint32_t full_height = touchpad_height;

			for (int i = 0; i < SCE_PAD_MAX_TOUCH_NUM; i++)
			{
				float touchPosX = (float)padData->touchData.touch[i].x / full_width;
				float touchPosY = (float)padData->touchData.touch[i].y / full_height;

				touchPad[i].id = padData->touchData.touch[i].id;
				touchPad[i].input = math::vector2(touchPosX, touchPosY);
			}
		}

		void monitor(ScePadData* padData)
		{
			if (!padData->connected)
				return;

			current_pad_data = *padData;

			memcpy(previous_buttons, current_buttons, sizeof(current_buttons));

			current_button_mask = current_pad_data.buttons;
			pressed_button_mask = current_button_mask & ~previous_button_mask;
			released_button_mask = ~current_button_mask & previous_button_mask;

			for (int i = 0; i < buttons::max; i++)
			{
				const uint32_t updateButtonMask = padData->buttons & GAMEPAD_BUTTONS[i];
				const uint32_t prevButtonMask = previous_pad_data.buttons & GAMEPAD_BUTTONS[i];

				const uint32_t pressed = (prevButtonMask ^ updateButtonMask) & updateButtonMask;
				const uint32_t released = (prevButtonMask ^ updateButtonMask) & ~updateButtonMask;

				current_buttons[i].pressed = pressed;
				current_buttons[i].released = released;
				current_buttons[i].input = (padData->buttons & GAMEPAD_BUTTONS[i]) ? 1.0f : 0.0f;
				current_buttons[i].duration = (current_buttons[i].input > 0.0f) ? (current_buttons[i].duration < 0.0f ? 0.0f : current_buttons[i].duration + (1.f / 60.f)) : -1.0f;
			}

			left_stick = calculateStickValue(padData->leftStick.x, padData->leftStick.y, 0.1f);
			right_stick = calculateStickValue(padData->rightStick.x, padData->rightStick.y, 0.1f);

			l2_pressure = static_cast<float>(padData->analogButtons.l2) / 255.0f;
			r2_pressure = static_cast<float>(padData->analogButtons.r2) / 255.0f;

			updateTouchpadValues(padData);

			previous_pad_data = current_pad_data;
			previous_button_mask = current_button_mask;
		}

		// Calls inside the two hooks right now. finalize() waits for this to drain before it
		// frees the trampolines (the originals are called through them) and the callbacks.
		std::atomic<int> in_flight{ 0 };

		struct in_hook
		{
			in_hook()  { in_flight.fetch_add(1); }
			~in_hook() { in_flight.fetch_sub(1); }
		};

		// Set by finalize(): a call that was already on its way in still reaches the original,
		// but no longer the callback (which belongs to a caller tearing down).
		std::atomic<bool> finalizing{ false };

		int scePadReadState(int handle, ScePadData* data)
		{
			in_hook busy;
			int res = scePadReadState_d.invoke<int>(handle, data);
			if (finalizing.load())
				return res;

			// On failure the buffer was not written: it holds whatever the game left in it.
			if (handle > 0 && res == SCE_OK)
			{
				if (should_monitor[state::read_state])
					monitor(data);

				if (callback[state::read_state])
					callback[state::read_state](data, 1);
			}

			return res;
		}

		int scePadRead(int handle, ScePadData* data, int num)
		{
			in_hook busy;
			int res = scePadRead_d.invoke<int>(handle, data, num);
			if (finalizing.load())
				return res;

			// scePadRead returns how many samples it wrote, oldest first: 0 when nothing new arrived
			// since the last read, negative on error. Only those are real; the rest of the buffer is
			// whatever the game left in it, and reading it as input produced phantom presses.
			if (handle > 0 && res > 0)
			{
				if (should_monitor[state::read])
					monitor(&data[res - 1]);

				if (callback[state::read])
					callback[state::read](data, res);
			}

			return res;
		}

		void register_callback(state::hook id, std::function<void(ScePadData*, int)> cb)
		{
			pad::callback[id] = cb;
		}

		void initialize(state::hook id, bool monitor, std::function<void(ScePadData*, int)> cb)
		{
			// set callback to be used in the hook.
			finalizing.store(false);
			callback[id] = cb;
			should_monitor[id] = monitor;

			// Refine the touchpad->screen mapping from the actual output resolution. This
			// uses the PS4-only SceVideoOutResolutionStatus API; Prospero (PS5) exposes a
			// different shape (SceVideoOutOutputStatus) and isn't wired up here, so it keeps
			// the 1920x1080 default set above.
#ifdef __ORBIS__
			int vo_handle = sceVideoOutOpen(SCE_USER_SERVICE_USER_ID_SYSTEM, SCE_VIDEO_OUT_BUS_TYPE_MAIN, 0, nullptr);
			if (vo_handle >= 0)
			{
				SceVideoOutResolutionStatus res_status{};
				if (sceVideoOutGetResolutionStatus(vo_handle, &res_status) == SCE_OK)
				{
					touchpad_width = res_status.fullWidth;
					touchpad_height = res_status.fullHeight;
				}
				else
				{
					LOG_WARNING("pad: sceVideoOutGetResolutionStatus failed, using default 1920x1080\n");
				}
			}
			else
			{
				LOG_WARNING("pad: sceVideoOutOpen failed (0x%08X), using default 1920x1080\n", vo_handle);
			}
#endif

			std::string pad_hook_name = "";
			switch (id)
			{
			case state::read:
				pad_hook_name = "scePadRead";
				break;
			case state::read_state:
				pad_hook_name = "scePadReadState";
				break;
			default:
				break;
			}

			LOG_DEBUG("initializing pad hook: %s\n", pad_hook_name.data());

			auto scePadReadStateAddr = resolve::get_export_address("libScePad.sprx", pad_hook_name);

			switch (id)
			{
			case state::read:
				detour_manager.create("scePadRead", scePadReadStateAddr, scePadRead);
				scePadRead_d = *detour_manager.get("scePadRead");
				detour_manager.enable("scePadRead");
				break;
			case state::read_state:
				detour_manager.create("scePadReadState", scePadReadStateAddr, scePadReadState);
				scePadReadState_d = *detour_manager.get("scePadReadState");
				detour_manager.enable("scePadReadState");
				break;
			default:
				break;
			}

			LOG_DEBUG("pad hook initialized: %s\n", pad_hook_name.data());
		}

		// Order matters: a game thread can be inside either hook (calling the original through
		// its trampoline, or our callback) at any moment.
		//  1. no new calls in, and calls already in skip the callback;
		//  2. wait for the ones inside to leave;
		//  3. only then free the trampolines and drop the callbacks.
		void finalize()
		{
			finalizing.store(true);
			detour_manager.disable("scePadRead");
			detour_manager.disable("scePadReadState");

			// A thread that took the patched jump just before the disable may not have counted
			// itself in yet: give it a moment to.
			sceKernelUsleep(20 * 1000);

			const uint64_t start = sceKernelGetProcessTime();
			while (in_flight.load() != 0)
			{
				if (sceKernelGetProcessTime() - start > 500000)
				{
					LOG_WARNING("pad: a hooked pad read did not return within 500 ms; removing the hooks anyway\n");
					break;
				}
				sceKernelUsleep(1000);
			}

			detour_manager.clear();
			for (int i = 0; i < state::max; i++)
			{
				callback[i] = nullptr;
				should_monitor[i] = false;
			}
		}
	}
}
