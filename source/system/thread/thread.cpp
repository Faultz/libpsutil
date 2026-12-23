#include "../../stdafx.h"
#include "thread.h"
#include "../logger/logger.h"
#include "../resolve/resolve.h"

namespace psutil
{
	thread::thread(void(*func)(void* arg), std::string name, void* data, int priority, bool detach)
	{
		sceKernelCreateEventFlag(&event_flag, name.c_str(), SCE_KERNEL_EVF_ATTR_MULTI, 0, NULL);
		error = scePthreadAttrInit(&attributes);
		if(detach)
			error = scePthreadAttrSetdetachstate(&attributes,SCE_PTHREAD_CREATE_DETACHED);
		error = scePthreadAttrSetschedpolicy(&attributes, SCE_KERNEL_SCHED_FIFO);
		SceKernelSchedParam p = { 0 };
		p.sched_priority = SCE_KERNEL_PRIO_FIFO_DEFAULT - priority;
		error = scePthreadAttrSetschedparam(&attributes, &p);

		this->name = name;
		thread_func = func;
		thread_arg = data;
		if(!detach)
			is_joinable = true;

		handle = nullptr;

		int res = scePthreadCreate(&handle, &attributes, entry_point, reinterpret_cast<void*>(this), name.c_str());
		if (res < 0)
			printf("scePthreadCreate failed: 0x%08X\n", res);

		sceKernelSetEventFlag(event_flag, state::running);
	}

	thread::~thread()
	{
		if (handle)
		{
			if (is_running())
			{
				if (is_joinable)
					join();
			}
		}

		scePthreadAttrDestroy(&attributes);
		sceKernelDeleteEventFlag(event_flag);
	}

	void thread::stop()
	{
		if (handle)
		{
			sceKernelClearEventFlag(event_flag, ~state::running);
		}
	}
	void thread::join()
	{
		if (handle)
		{
			scePthreadJoin(handle, nullptr);
		}
	}
	void thread::detach()
	{
		if (handle)
		{
			scePthreadDetach(handle);
		}
	}
	bool thread::joinable() const
	{
		return is_joinable;
	}
	bool thread::is_running() const
	{
		return sceKernelPollEventFlag(event_flag, state::running, SCE_KERNEL_EVF_WAITMODE_AND, nullptr) == 0;
	}

	void* thread::entry()
	{
		error = sceKernelWaitEventFlag(event_flag, state::running, SCE_KERNEL_EVF_WAITMODE_AND, nullptr, nullptr);
		if (error < 0)
		{
			LOG_ERROR("Failed to wait for event flag: 0x%08X\n", error);
			return nullptr;
		}

		if (thread_func)
		{
			thread_func(thread_arg);
		}

		scePthreadExit(nullptr);
		return nullptr;
	}
	void thread::sleep(unsigned int ms)
	{
		sceKernelUsleep(ms * 1000);
	}

	void* thread::entry_point(void* arg)
	{
		return static_cast<thread*>(arg)->entry();
	}

	namespace threading
	{
		// libkernel is always module handle 0x2001: libkernel.sprx in games, libkernel_sys.sprx in
		// system processes (GnmCompositor, ...), where loading "libkernel.sprx" by name fails.
		static constexpr int k_libkernel_handle = 0x2001;

		uintptr_t resolve_kernel_base()
		{
			SceKernelModuleInfo info;
			memset(&info, 0, sizeof(info));
			info.size = sizeof(info);
			if (sceKernelGetModuleInfo(k_libkernel_handle, &info) != 0)
			{
				LOG_ERROR("Failed to resolve libkernel base address (module 0x%x)\n", k_libkernel_handle);
				return 0;
			}
			return reinterpret_cast<uintptr_t>(info.segmentInfo[0].address);
		}

		// Head of libkernel's pthread list (the one pthread_suspend_all_np / pthread_resume_all_np
		// walk through posix_thread::next). It used to be read at a fixed 0x58248, which only holds
		// for some libkernel builds, and at offset 0 (libkernel's first code bytes) for
		// libkernel_sys. pthread_resume_all_np loads it the same way in libkernel and libkernel_sys:
		//   lea rax, [rip + head] (48 8D 05 rel32) ; mov rbx, [rax] (48 8B 18)
		static posix_thread** thread_list_head()
		{
			static bool           searched = false;
			static posix_thread** head     = nullptr;
			if (searched)
				return head;
			searched = true;

			void* fn = nullptr;
			if (sceKernelDlsym(k_libkernel_handle, "pthread_resume_all_np", &fn) != 0 || !fn)
			{
				LOG_ERROR("pthread_resume_all_np not found; thread enumeration unavailable\n");
				return nullptr;
			}

			const uint8_t* p = static_cast<const uint8_t*>(fn);
			for (int i = 0; i < 0x80; i++)
			{
				if (p[i] == 0x48 && p[i + 1] == 0x8D && p[i + 2] == 0x05 && p[i + 7] == 0x48 && p[i + 8] == 0x8B && p[i + 9] == 0x18)
				{
					int32_t rel;
					memcpy(&rel, p + i + 3, 4);
					head = reinterpret_cast<posix_thread**>(const_cast<uint8_t*>(p + i + 7) + rel);
					return head;
				}
			}

			LOG_ERROR("thread list not found in pthread_resume_all_np; thread enumeration unavailable\n");
			return nullptr;
		}

		posix_thread* get_thread(std::function<bool(posix_thread*)> callback)
		{
#if _SCE_TARGET_OS_ORBIS
			posix_thread** head = thread_list_head();
			if (!head)
				return nullptr;
			auto cur_thread = *head;
			while (cur_thread != nullptr)
			{
				if(callback(cur_thread))
					return cur_thread;

				cur_thread = cur_thread->next;
			}

			return nullptr;
#elif _SCE_TARGET_OS_PROSPERO
			// thread_offset (0x0058248) is a reverse-engineered offset into a specific
			// PS4 libkernel.sprx build's data section, pointing at the head of the
			// FreeBSD-derived thread list (see the matching note on the same offset in
			// minhook's hook.cpp — EnumerateThreads). It hasn't been re-derived for
			// Prospero's libkernel (different binary, near-certainly a different
			// offset), so walking it here would read arbitrary memory as if it were a
			// linked list. Every threading::* function that enumerates "all threads"
			// (get_threads/get_by_id/get_by_name/count/freeze(bool,bool)) goes through
			// this one function, so gating it here alone is enough to make all of them
			// safe no-ops on Prospero instead of crashing. threading::get_current(),
			// create(), join(), detach(), freeze(ScePthread,...) (the single-thread
			// overload) don't go through here and are unaffected.
			(void)callback;
			return nullptr;
#endif
		}

		posix_thread* get_current()
		{
			return reinterpret_cast<posix_thread*>(scePthreadSelf());
		}

		posix_thread* get_by_id(int id)
		{
			auto resolved_kernel = resolve_kernel_base();
			if (!resolved_kernel)
				return nullptr;

			return get_thread([&](posix_thread* thread) {
				if (thread->tid == id)
					return true;

				return false;
				});
		}

		posix_thread* get_by_name(const std::string& name)
		{
			auto resolved_kernel = resolve_kernel_base();
			if (!resolved_kernel)
				return nullptr;

			return get_thread([&](posix_thread* thread) {
				if (get_name(thread) == name)
					return true;
				
				return false;
				});
		}

		std::string get_name(posix_thread* thread)
		{
			char threadName[256];
			auto res = sceKernelGetThreadName(thread->tid, threadName);
			if (res < 0)
			{
				LOG_ERROR("Failed to get thread name: 0x%08X\n", res);
				return "";
			}

			return threadName;
		}
		std::vector<posix_thread*> get_threads()
		{
			std::vector<posix_thread*> threads;

			auto resolved_kernel = resolve_kernel_base();
			if (!resolved_kernel)
				return threads;

			get_thread([&](posix_thread* thread) {
				threads.push_back(thread);

				return false;
				});

			return threads;
		}
		size_t count()
		{
			auto resolved_kernel = resolve_kernel_base();
			if (!resolved_kernel)
				return 0;

			size_t count;
			get_thread([&](posix_thread* thread) {
				count++;
				return false;
				});

			return count;
		}

		bool freeze(ScePthread thread, bool freeze_user_ctx)
		{
			if (freeze_user_ctx)
			{
				auto res = pthread_suspend_user_context_np(reinterpret_cast<posix_thread*>(thread));
				if (res < 0)
				{
					LOG_ERROR("Failed to freeze user context: 0x%08X\n", res);
					return false;
				}

				return true;
			}
			else
			{
				auto res = pthread_suspend_np(reinterpret_cast<posix_thread*>(thread));
				if (res < 0)
				{
					LOG_ERROR("Failed to freeze thread: 0x%08lX\n", res);
					return false;
				}
				return true;
			}
		}

		bool unfreeze(ScePthread thread, bool unfreeze_user_ctx)
		{
			if (unfreeze_user_ctx)
			{
				auto res = pthread_resume_user_context_np(reinterpret_cast<posix_thread*>(thread));
				if (res < 0)
				{
					LOG_ERROR("Failed to unfreeze user context: 0x%08X\n", res);
					return false;
				}
				return true;
			}
			else
			{
				auto res = pthread_resume_np(reinterpret_cast<posix_thread*>(thread));
				if (res < 0)
				{
					LOG_ERROR("Failed to unfreeze thread: 0x%08lX\n", res);
					return false;
				}
				return true;
			}
		}

		std::vector<posix_thread*> freeze(bool freeze_user_ctx, bool freeze_current)
		{
			auto threads = get_threads();

			for (auto thread : threads)
			{
				if(!freeze_current)
					if (thread == get_current())
						continue;

				if (!freeze(reinterpret_cast<ScePthread>(thread), freeze_user_ctx))
					threads.erase(std::remove(threads.begin(), threads.end(), thread), threads.end());
			}

			return threads;
		}

		void unfreeze(const std::vector<posix_thread*>& threads, bool unfreeze_user_ctx)
		{
			for (auto thread : threads)
			{
				unfreeze(reinterpret_cast<ScePthread>(thread), unfreeze_user_ctx);
			}
		}

		ScePthread create(const std::string& name, void* (*func)(void*), bool joinable, void* arg)
		{
			ScePthread thr;
			auto res = scePthreadCreate(&thr, nullptr, func, arg, name.c_str());
			if (res < 0)
			{
				LOG_ERROR("Failed to create thread: 0x%08X\n", res);
				return thr;
			}

			if (joinable)
			{
				res = scePthreadJoin(thr, nullptr);
				if (res < 0)
				{
					LOG_ERROR("Failed to join thread: 0x%08X\n", res);
					return thr;
				}
			}

			return thr;
		}
		bool join(ScePthread thread)
		{
			auto res = scePthreadJoin(thread, nullptr);
			if (res < 0)
			{
				LOG_ERROR("Failed to join thread: 0x%08X\n", res);
				return false;
			}
			return true;
		}

		bool detach(ScePthread thread)
		{
			auto res = scePthreadDetach(thread);
			if (res < 0)
			{
				LOG_ERROR("Failed to detach thread: 0x%08X\n", res);
				return false;
			}
			return true;
		}

		void sleep(unsigned int ms)
		{
			sceKernelUsleep(ms * 1000);
		}
	}

	namespace thread_pool
	{
		void thread_worker()
		{
			while (true)
			{
				try
				{
					std::function<void()> job;
					{
						std::unique_lock<std::mutex> lock(internal::mtx);
						internal::cv.wait(lock, []()
							{
								return !internal::tasks.empty() || !internal::is_running;
							});

						if (!internal::is_running && internal::tasks.empty())
							return;

						job = std::move(internal::tasks.front());
						internal::tasks.pop();
					}

					if (job)
						job();
				}
				catch (const std::exception& e)
				{
					LOG_ERROR("ThreadWorker Exception: %s\n", e.what());
				}
				catch (...)
				{
					LOG_ERROR("ThreadWorker Exception: Unknown\n");
					break;
				}
			}
		}

		void initialize(int count)
		{
			internal::workers.resize(count);

			LOG_INFO("Starting thread pool with %i threads\n", count);

			internal::is_running = true;
			
			int i = 0;
			for (auto& worker : internal::workers)
			{
				auto thread_name = string::format("psutil_thread_%i", i);

				auto initializer = [=]()
					{
						LOG_WARNING("Starting thread: %s\n", thread_name.data());

						thread_worker();

						LOG_WARNING("Thread %s has stopped\n", thread_name.data());
					};

				worker = std::thread(thread_name.c_str(), initializer);

				int cpu = 5;
				const static uint cAllCoresMask = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) | (1 << 5);
				uint mask = (cpu >= 0) ? (1 << cpu) : cAllCoresMask;

				auto native_handle = worker.native_handle();
				scePthreadSetaffinity(native_handle, mask);
				SceKernelSchedParam p = { SCE_KERNEL_PRIO_FIFO_DEFAULT - 15 };
				scePthreadSetschedparam(native_handle, SCE_KERNEL_SCHED_FIFO, &p);

				i++;
			}
		}
		void finalize()
		{
			if(!internal::is_running)
				return;

			LOG_WARNING("Stopping thread pool\n");
			{
				std::unique_lock<std::mutex> lock(internal::mtx);

				internal::mtx.unlock();
				internal::is_running = false;
			}
			
			internal::cv.notify_all();

			for (auto& worker : internal::workers)
			{
				if (worker.joinable())
					worker.join();
			}

			internal::workers.clear();

			LOG_SUCCESS("Thread pool stopped\n");
		}
	}
}