#pragma once

#include <cstddef>
#include <cstdint>

typedef uint8_t byte;

namespace SaveData
{
	struct SaveGame
	{
		uint32_t score = 0u;
	};

	struct SaveFile
	{
		byte* data = nullptr;
		size_t length = 0u;

		bool IsValid() const { return data != nullptr && length > 0u; }
	};

	class SaveSystem
	{
	public:
		SaveSystem();
		~SaveSystem();

		SaveSystem( const SaveSystem& ) = delete;
		SaveSystem& operator=( const SaveSystem& ) = delete;
		SaveSystem( SaveSystem&& ) = delete;
		SaveSystem& operator=( SaveSystem&& ) = delete;

		bool Initialize();
		void Shutdown();

		bool Save( const SaveFile& save, const char* name );
		SaveFile Load( const char* name );

		// Load returns an owned buffer. Release it when it is no longer needed.
		void Free( SaveFile& save ) const;

	private:
		struct PlatformState;
		PlatformState* m_platformState;
	};
}