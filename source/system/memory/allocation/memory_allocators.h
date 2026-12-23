#pragma once

// Memory allocators - standard includes provided by stdafx.h
// Depends on: memory

#include "../memory.h"

#include <scebase_common.h>

// direct_memory_allocator optionally registers its allocations with the platform's GPU
// debugger (Razor/PA) so allocations show up with a name instead of a raw address.
// That's Gnm::OwnerHandle on ORBIS; the Agc equivalent is
// Agc::ResourceRegistration::OwnerHandle — see the #if _SCE_TARGET_OS_PROSPERO blocks
// in memory_allocators.cpp.
#if _SCE_TARGET_OS_PROSPERO
#include <agc/core/resourceregistration.h>
#endif

namespace psutil
{
	namespace memory
	{
		class allocator
		{
		public:
			~allocator();

			void clear();
			void* allocate(const size_t length);
			void* reallocate(void* data, const size_t length);
			template<typename T>
			T* allocate(const size_t count)
			{
				return static_cast<T*>(allocate(sizeof(T) * count));
			}
			template<typename T>
			T* allocate()
			{
				return allocate<T>(sizeof(T));
			}
			template<typename T>
			void free(T* data)
			{
				free(static_cast<void*>(data));
			}
			void free(void* data);
			void free(const void* data);
			bool empty();
		private:
			std::mutex mtx;
			std::vector<void*> pointers;
		};

		class Chunk
		{
		public:
			Chunk(size_t size, void* ptr = nullptr, Chunk* prev = nullptr, Chunk* next = nullptr)
				: size(size), ptr(ptr), prev(prev), next(next) {
			}
			bool operator<(const Chunk& rhs) const
			{
				return (size < rhs.size) || (size == rhs.size
					&& (!rhs.ptr || reinterpret_cast<size_t>(ptr) < reinterpret_cast<size_t>(rhs.ptr)));
			}
			bool operator==(const Chunk& rhs) const
			{
				return ptr == rhs.ptr && size == rhs.size;
			}

			size_t size;
			void* ptr;
			Chunk* prev;
			Chunk* next;
		};

		class heap_allocator
		{
		public:
			heap_allocator() = default;
			heap_allocator(void* start, size_t size, const std::string& name);
			~heap_allocator();

			void set(void* start, size_t size, const std::string& name);

			void* allocate(size_t size, size_t alignment = 16, const std::string& name = "");
			void free(void* ptr);

			void clear();

			struct chunk_compare
			{
				bool operator()(const Chunk* lhs, const Chunk* rhs) const;
			};

			void* map_start;
			size_t cached_size;
			size_t current_size;
			std::string name;
			std::mutex mtx;
			std::set<Chunk*, chunk_compare> free_chunks;
			std::unordered_map<void*, Chunk*> chunks;
		};

		class mapped_allocator : public heap_allocator
		{
		public:
			mapped_allocator() = default;
			mapped_allocator(size_t size, int protection = SCE_KERNEL_PROT_CPU_ALL, int flags = 0x1000 | 0x2, uintptr_t address = process_base_address);
			mapped_allocator(const mapped_allocator&) = delete;
			virtual ~mapped_allocator();

			void initialize(size_t size, int protection = SCE_KERNEL_PROT_CPU_ALL, int flags = 0x1000 | 0x2, uintptr_t address = process_base_address);

			template<typename T>
			T* allocate(const size_t count)
			{
				return static_cast<T*>(allocate(sizeof(T) * count, std::string("")));
			}

			void* allocate(size_t size, const std::string& name = "");

			uintptr_t base;
			bool initialised;
		};

		class direct_memory_allocator : public heap_allocator
		{
		public:
			direct_memory_allocator() = default;
			direct_memory_allocator(size_t size, SceKernelMemoryType type, std::string name = "", size_t end = SCE_KERNEL_MAIN_DMEM_SIZE, int protection = SCE_KERNEL_PROT_CPU_RW | SCE_KERNEL_PROT_GPU_RW);
			direct_memory_allocator(void* ptr, size_t size, SceKernelMemoryType type, std::string name = "", int protection = SCE_KERNEL_PROT_CPU_RW | SCE_KERNEL_PROT_GPU_RW);
			virtual ~direct_memory_allocator();

			void initialize(size_t size, SceKernelMemoryType type, std::string name = "", size_t end = SCE_KERNEL_MAIN_DMEM_SIZE, int protection = SCE_KERNEL_PROT_CPU_RW | SCE_KERNEL_PROT_GPU_RW);

			// The same pool over flexible memory mapped with CPU and GPU access, for when direct memory
			// is not available (a game that already took all it is shown). Cached, GPU-coherent ("onion"
			// like) memory: fine for command buffers, constants and small textures. `start` stays 0.
			void initialize_flexible(size_t size, std::string name = "");

			template<typename T>
			T* allocate(const size_t count, size_t alignment = 16)
			{
				return static_cast<T*>(allocate(sizeof(T) * count, alignment));
			}

			void* allocate(size_t size, size_t alignment = 16, const std::string& name = "");
#if _SCE_TARGET_OS_ORBIS
			void* allocate(const sce::Gnm::SizeAlign& sizeAlign, const std::string& name = "");
#elif _SCE_TARGET_OS_PROSPERO
			void* allocate(const sce::Agc::SizeAlign& sizeAlign, const std::string& name = "");
#endif

			off_t start;
			bool initialised;
			bool reserved;
			bool flexible = false;   // initialize_flexible(): released as flexible memory, not direct
			SceKernelMemoryType type;

			// Kept public — render_context.cpp's shaders.cpp/texture.cpp (ORBIS-only)
			// pass this straight into sce::Gnm::registerResource() themselves rather
			// than going through this class, so it can't be made private.
#if _SCE_TARGET_OS_ORBIS
			sce::Gnm::OwnerHandle owner_handle;
#elif _SCE_TARGET_OS_PROSPERO
			sce::Agc::ResourceRegistration::OwnerHandle owner_handle;
#endif

		private:
			// Registers/unregisters this allocation with the platform's GPU debugger
			// (Razor/PA) so it shows up under `name` instead of a raw address — the one
			// place the Gnm::OwnerHandle vs Agc::ResourceRegistration::OwnerHandle split
			// lives, instead of being duplicated across every constructor/destructor.
			void register_pa_owner(const std::string& name);
			void unregister_pa_owner();
		};
	}
}