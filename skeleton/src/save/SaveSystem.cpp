#include "SaveSystemAPI.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <string>

#if defined(PLATFORM_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#elif defined(PLATFORM_PROSPERO)
#include <save_data.h>
#include <user_service.h>
#include <kernel.h>
#include <_fs.h>
#else
#error "SaveSystem requires either PLATFORM_WINDOWS or PLATFORM_PROSPERO."
#endif

namespace
{
#if defined(PLATFORM_PROSPERO)
	const size_t MAX_SAVE_SIZE = 64u * 1024u * 1024u;

	bool IsValidSaveName( const char* name )
	{
		if ( name == nullptr || name[0] == '\0' ) return false;
		size_t length = 0u;
		for ( const unsigned char* c = reinterpret_cast<const unsigned char*>( name ); *c != '\0'; ++c )
		{
			if ( ++length > 64u ) return false;
			if ( !( ( *c >= 'a' && *c <= 'z' ) || ( *c >= 'A' && *c <= 'Z' ) || ( *c >= '0' && *c <= '9' ) || *c == '_' || *c == '-' ) ) return false;
		}
		return true;
	}

	void MakeDirectoryName( const char* name, SceSaveDataDirName& dirName )
	{
		(void)name;
		std::memset( dirName.data, 0, sizeof( dirName.data ) );
		std::snprintf( dirName.data, sizeof( dirName.data ), "mmpSave" );
	}

	void MakeFileName( const char* name, char* path, size_t pathSize )
	{
		std::snprintf( path, pathSize, "%s.sav", name );
	}
#endif
#if defined(PLATFORM_WINDOWS)
	const size_t SAVE_HEADER_SIZE = 24u;
	const size_t MAX_SAVE_SIZE = 64u * 1024u * 1024u;
	const char SAVE_MAGIC[8] = { 'M', 'M', 'S', 'A', 'V', 'E', '0', '1' };
	const uint32_t SAVE_FORMAT_VERSION = 1u;
	volatile LONG temporaryFileCounter = 0;

	enum class FileReadResult
	{
		Valid,
		Missing,
		Corrupt,
		Error
	};

	void LogWindowsError( const char* operation, DWORD error )
	{
		std::fprintf( stderr, "%s failed with Windows error %lu.\n",
			operation, static_cast<unsigned long>( error ) );
	}

	bool IsValidSaveName( const char* name )
	{
		if ( name == nullptr || name[0] == '\0' )
		{
			return false;
		}

		size_t length = 0u;
		for ( const unsigned char* character = reinterpret_cast<const unsigned char*>( name );
			*character != '\0'; ++character )
		{
			if ( ++length > 64u )
			{
				return false;
			}

			if ( !( ( *character >= 'a' && *character <= 'z' )
				|| ( *character >= 'A' && *character <= 'Z' )
				|| ( *character >= '0' && *character <= '9' )
				|| *character == '_' || *character == '-' ) )
			{
				return false;
			}
		}

		return true;
	}

	void WriteUInt32( byte* destination, uint32_t value )
	{
		for ( unsigned int i = 0; i < 4u; ++i )
		{
			destination[i] = static_cast<byte>( ( value >> ( i * 8u ) ) & 0xffu );
		}
	}

	uint32_t ReadUInt32( const byte* source )
	{
		uint32_t value = 0u;
		for ( unsigned int i = 0; i < 4u; ++i )
		{
			value |= static_cast<uint32_t>( source[i] ) << ( i * 8u );
		}
		return value;
	}

	void WriteUInt64( byte* destination, uint64_t value )
	{
		for ( unsigned int i = 0; i < 8u; ++i )
		{
			destination[i] = static_cast<byte>( ( value >> ( i * 8u ) ) & 0xffu );
		}
	}

	uint64_t ReadUInt64( const byte* source )
	{
		uint64_t value = 0u;
		for ( unsigned int i = 0; i < 8u; ++i )
		{
			value |= static_cast<uint64_t>( source[i] ) << ( i * 8u );
		}
		return value;
	}

	uint32_t CalculateChecksum( const byte* data, size_t length )
	{
		uint32_t checksum = 2166136261u;
		for ( size_t i = 0; i < length; ++i )
		{
			checksum = ( checksum ^ data[i] ) * 16777619u;
		}
		return checksum;
	}

	void BuildHeader( const SaveData::SaveFile& save, byte* header )
	{
		for ( size_t i = 0; i < sizeof( SAVE_MAGIC ); ++i )
		{
			header[i] = static_cast<byte>( SAVE_MAGIC[i] );
		}
		WriteUInt32( header + 8u, SAVE_FORMAT_VERSION );
		WriteUInt64( header + 12u, static_cast<uint64_t>( save.length ) );
		WriteUInt32( header + 20u, CalculateChecksum( save.data, save.length ) );
	}

	bool WriteAll( HANDLE file, const byte* data, size_t length )
	{
		size_t written = 0u;
		while ( written < length )
		{
			const size_t remaining = length - written;
			const DWORD chunkSize = remaining > static_cast<size_t>( MAXDWORD )
				? MAXDWORD : static_cast<DWORD>( remaining );
			DWORD bytesWritten = 0;
			if ( !WriteFile( file, data + written, chunkSize, &bytesWritten, nullptr ) )
			{
				LogWindowsError( "WriteFile", GetLastError() );
				return false;
			}
			if ( bytesWritten == 0u )
			{
				std::fprintf( stderr, "WriteFile wrote no save data.\n" );
				return false;
			}
			written += bytesWritten;
		}
		return true;
	}

	bool ReadAll( HANDLE file, byte* data, size_t length )
	{
		size_t read = 0u;
		while ( read < length )
		{
			const size_t remaining = length - read;
			const DWORD chunkSize = remaining > static_cast<size_t>( MAXDWORD )
				? MAXDWORD : static_cast<DWORD>( remaining );
			DWORD bytesRead = 0;
			if ( !ReadFile( file, data + read, chunkSize, &bytesRead, nullptr ) )
			{
				LogWindowsError( "ReadFile", GetLastError() );
				return false;
			}
			if ( bytesRead == 0u )
			{
				std::fprintf( stderr, "Unexpected end of save file.\n" );
				return false;
			}
			read += bytesRead;
		}
		return true;
	}

	FileReadResult ReadSaveFile( const std::wstring& path, SaveData::SaveFile& save )
	{
		HANDLE file = CreateFileW( path.c_str(), GENERIC_READ,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
			OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
		if ( file == INVALID_HANDLE_VALUE )
		{
			const DWORD error = GetLastError();
			if ( error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND )
			{
				return FileReadResult::Missing;
			}
			LogWindowsError( "Opening save file", error );
			return FileReadResult::Error;
		}

		LARGE_INTEGER fileSize = {};
		if ( !GetFileSizeEx( file, &fileSize ) )
		{
			const DWORD error = GetLastError();
			CloseHandle( file );
			LogWindowsError( "Getting save file size", error );
			return FileReadResult::Error;
		}
		if ( fileSize.QuadPart < static_cast<LONGLONG>( SAVE_HEADER_SIZE )
			|| fileSize.QuadPart > static_cast<LONGLONG>( SAVE_HEADER_SIZE + MAX_SAVE_SIZE ) )
		{
			if ( !CloseHandle( file ) )
			{
				LogWindowsError( "Closing invalid save file", GetLastError() );
			}
			return FileReadResult::Corrupt;
		}

		byte header[SAVE_HEADER_SIZE] = {};
		if ( !ReadAll( file, header, sizeof( header ) ) )
		{
			if ( !CloseHandle( file ) )
			{
				LogWindowsError( "Closing unreadable save file", GetLastError() );
			}
			return FileReadResult::Corrupt;
		}

		bool validHeader = true;
		for ( size_t i = 0; i < sizeof( SAVE_MAGIC ); ++i )
		{
			validHeader = validHeader && header[i] == static_cast<byte>( SAVE_MAGIC[i] );
		}

		const uint64_t dataLength = ReadUInt64( header + 12u );
		if ( !validHeader || ReadUInt32( header + 8u ) != SAVE_FORMAT_VERSION
			|| dataLength == 0u || dataLength > MAX_SAVE_SIZE
			|| dataLength + SAVE_HEADER_SIZE != static_cast<uint64_t>( fileSize.QuadPart ) )
		{
			if ( !CloseHandle( file ) )
			{
				LogWindowsError( "Closing invalid save file", GetLastError() );
			}
			return FileReadResult::Corrupt;
		}

		byte* data = new ( std::nothrow ) byte[static_cast<size_t>( dataLength )];
		if ( data == nullptr )
		{
			if ( !CloseHandle( file ) )
			{
				LogWindowsError( "Closing save file", GetLastError() );
			}
			std::fprintf( stderr, "Could not allocate memory to load save file.\n" );
			return FileReadResult::Error;
		}

		if ( !ReadAll( file, data, static_cast<size_t>( dataLength ) ) )
		{
			delete[] data;
			if ( !CloseHandle( file ) )
			{
				LogWindowsError( "Closing unreadable save file", GetLastError() );
			}
			return FileReadResult::Corrupt;
		}

		if ( !CloseHandle( file ) )
		{
			delete[] data;
			LogWindowsError( "Closing save file", GetLastError() );
			return FileReadResult::Error;
		}

		if ( CalculateChecksum( data, static_cast<size_t>( dataLength ) ) != ReadUInt32( header + 20u ) )
		{
			delete[] data;
			return FileReadResult::Corrupt;
		}

		save.data = data;
		save.length = static_cast<size_t>( dataLength );
		return FileReadResult::Valid;
	}

	std::wstring MakePath( const std::wstring& directory, const char* name, const wchar_t* suffix )
	{
		std::wstring path = directory;
		path += L"\\";
		while ( *name != '\0' )
		{
			path += static_cast<wchar_t>( static_cast<unsigned char>( *name ) );
			++name;
		}
		path += suffix;
		return path;
	}

	std::wstring MakeTemporaryPath( const std::wstring& directory, const char* name )
	{
		const LONG counter = InterlockedIncrement( &temporaryFileCounter );
		std::wstring path = MakePath( directory, name, L".tmp-" );
		path += std::to_wstring( GetCurrentProcessId() );
		path += L"-";
		path += std::to_wstring( counter );
		return path;
	}

	void DeleteTemporaryFile( const std::wstring& path );

	bool WriteTemporarySave( const std::wstring& path, const SaveData::SaveFile& save )
	{
		HANDLE file = CreateFileW( path.c_str(), GENERIC_WRITE, 0, nullptr,
			CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr );
		if ( file == INVALID_HANDLE_VALUE )
		{
			LogWindowsError( "Creating temporary save file", GetLastError() );
			return false;
		}

		byte header[SAVE_HEADER_SIZE] = {};
		BuildHeader( save, header );
		bool success = WriteAll( file, header, sizeof( header ) )
			&& WriteAll( file, save.data, save.length );
		if ( success && !FlushFileBuffers( file ) )
		{
			LogWindowsError( "Flushing temporary save file", GetLastError() );
			success = false;
		}

		if ( !CloseHandle( file ) )
		{
			LogWindowsError( "Closing temporary save file", GetLastError() );
			success = false;
		}

		if ( !success )
		{
			DeleteTemporaryFile( path );
		}
		return success;
	}

	bool RestoreBackupToPrimary( const std::wstring& backup, const std::wstring& primary )
	{
		if ( !CopyFileW( backup.c_str(), primary.c_str(), TRUE ) )
		{
			LogWindowsError( "Restoring save backup", GetLastError() );
			return false;
		}
		return true;
	}

	void DeleteTemporaryFile( const std::wstring& path )
	{
		if ( !DeleteFileW( path.c_str() ) && GetLastError() != ERROR_FILE_NOT_FOUND )
		{
			LogWindowsError( "Removing temporary save file", GetLastError() );
		}
	}
#endif
}

struct SaveData::SaveSystem::PlatformState
{
#if defined(PLATFORM_WINDOWS)
	std::wstring saveDirectory;
#elif defined(PLATFORM_PROSPERO)
	SceUserServiceUserId userId;
	SceSaveDataTransactionResourceId transaction;
	bool userInitialized;
	bool saveInitialized;
#endif
	bool initialized = false;
};

SaveData::SaveSystem::SaveSystem()
	: m_platformState( new ( std::nothrow ) PlatformState() )
{
#if defined(PLATFORM_PROSPERO)
	if ( m_platformState != nullptr )
	{
		m_platformState->userId = SCE_USER_SERVICE_USER_ID_INVALID;
		m_platformState->transaction = SCE_SAVE_DATA_TRANSACTION_RESOURCE_ID_INVALID;
		m_platformState->userInitialized = false;
		m_platformState->saveInitialized = false;
	}
#endif
}

SaveData::SaveSystem::~SaveSystem()
{
	Shutdown();
	delete m_platformState;
}

bool SaveData::SaveSystem::Initialize()
{
	if ( m_platformState == nullptr )
	{
		std::fprintf( stderr, "Could not allocate save-system platform state.\n" );
		return false;
	}
	if ( m_platformState->initialized ) return true;

#if defined(PLATFORM_WINDOWS)
	const DWORD requiredSize = GetEnvironmentVariableW( L"LOCALAPPDATA", nullptr, 0 );
	if ( requiredSize == 0u ) { LogWindowsError( "Reading LOCALAPPDATA", GetLastError() ); return false; }
	std::wstring localAppData( requiredSize, L'\0' );
	const DWORD copiedSize = GetEnvironmentVariableW( L"LOCALAPPDATA", &localAppData[0], requiredSize );
	if ( copiedSize == 0u || copiedSize >= requiredSize ) { LogWindowsError( "Reading LOCALAPPDATA", GetLastError() ); return false; }
	localAppData.resize( copiedSize );
	std::wstring applicationDirectory = localAppData + L"\\CourseDevProject";
	if ( !CreateDirectoryW( applicationDirectory.c_str(), nullptr ) && GetLastError() != ERROR_ALREADY_EXISTS ) { LogWindowsError( "Creating save directory", GetLastError() ); return false; }
	m_platformState->saveDirectory = applicationDirectory + L"\\Saves";
	if ( !CreateDirectoryW( m_platformState->saveDirectory.c_str(), nullptr ) && GetLastError() != ERROR_ALREADY_EXISTS )
	{ LogWindowsError( "Creating save directory", GetLastError() ); m_platformState->saveDirectory.clear(); return false; }
	m_platformState->initialized = true;
	return true;
#elif defined(PLATFORM_PROSPERO)
	SceUserServiceLoginUserIdList loginUsers = {};
	int32_t result = sceUserServiceGetLoginUserIdList( &loginUsers );
	m_platformState->userId = SCE_USER_SERVICE_USER_ID_INVALID;
	if ( result >= 0 )
	{
		for ( uint32_t i = 0u; i < SCE_USER_SERVICE_MAX_LOGIN_USERS; ++i )
		{
			if ( loginUsers.userId[i] != SCE_USER_SERVICE_USER_ID_INVALID )
			{
				m_platformState->userId = loginUsers.userId[i];
				break;
			}
		}
	}
	if ( m_platformState->userId == SCE_USER_SERVICE_USER_ID_INVALID )
	{
		result = sceUserServiceGetInitialUser( &m_platformState->userId );
	}
	m_platformState->userInitialized = false;
	if ( m_platformState->userId == SCE_USER_SERVICE_USER_ID_INVALID )
	{ std::fprintf( stderr, "Could not obtain an active PS5 user.\n" ); return false; }
	std::fprintf( stderr, "Prospero save user ID: %d\n", static_cast<int>( m_platformState->userId ) );

	result = sceSaveDataInitialize3( nullptr );
	if ( result < 0 ) { std::fprintf( stderr, "sceSaveDataInitialize3 failed with 0x%08x.\n", static_cast<unsigned int>( result ) ); return false; }
	m_platformState->saveInitialized = true;
	const int32_t transaction = sceSaveDataCreateTransactionResource( 0u );
	if ( transaction < 0 ) { std::fprintf( stderr, "sceSaveDataCreateTransactionResource failed with 0x%08x.\n", static_cast<unsigned int>( transaction ) ); return false; }
	m_platformState->transaction = static_cast<SceSaveDataTransactionResourceId>( transaction );
	m_platformState->initialized = true;
	return true;
#else
	return false;
#endif
}

void SaveData::SaveSystem::Shutdown()
{
	if ( m_platformState != nullptr )
	{
#if defined(PLATFORM_WINDOWS)
		m_platformState->saveDirectory.clear();
#elif defined(PLATFORM_PROSPERO)
		if ( m_platformState->transaction != SCE_SAVE_DATA_TRANSACTION_RESOURCE_ID_INVALID )
		{
			sceSaveDataDeleteTransactionResource( m_platformState->transaction );
			m_platformState->transaction = SCE_SAVE_DATA_TRANSACTION_RESOURCE_ID_INVALID;
		}
		if ( m_platformState->saveInitialized ) sceSaveDataTerminate();
		m_platformState->saveInitialized = false;
		m_platformState->userInitialized = false;
#endif
		m_platformState->initialized = false;
	}
}

bool SaveData::SaveSystem::Save( const SaveFile& save, const char* name )
{
#if defined(PLATFORM_WINDOWS)
	if ( m_platformState == nullptr || !m_platformState->initialized )
	{
		std::fprintf( stderr, "SaveSystem::Save called before Initialize.\n" );
		return false;
	}
	if ( !IsValidSaveName( name ) || !save.IsValid() || save.length > MAX_SAVE_SIZE )
	{
		std::fprintf( stderr, "SaveSystem::Save received an invalid name or data buffer.\n" );
		return false;
	}

	const std::wstring primary = MakePath( m_platformState->saveDirectory, name, L".sav" );
	const std::wstring backup = MakePath( m_platformState->saveDirectory, name, L".bak" );
	const std::wstring temporary = MakeTemporaryPath( m_platformState->saveDirectory, name );

	SaveFile existingSave;
	const FileReadResult existingResult = ReadSaveFile( primary, existingSave );
	Free( existingSave );
	if ( existingResult == FileReadResult::Error )
	{
		std::fprintf( stderr, "Save aborted because the existing save could not be read safely.\n" );
		return false;
	}

	if ( !WriteTemporarySave( temporary, save ) )
	{
		return false;
	}

	const bool rotatePrimaryToBackup = existingResult == FileReadResult::Valid;
	if ( rotatePrimaryToBackup
		&& !MoveFileExW( primary.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
	{
		LogWindowsError( "Rotating current save to backup", GetLastError() );
		DeleteTemporaryFile( temporary );
		return false;
	}

	if ( !MoveFileExW( temporary.c_str(), primary.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
	{
		const DWORD error = GetLastError();
		LogWindowsError( "Promoting new save file", error );
		DeleteTemporaryFile( temporary );
		if ( rotatePrimaryToBackup )
		{
			RestoreBackupToPrimary( backup, primary );
		}
		return false;
	}

	return true;
#elif defined(PLATFORM_PROSPERO)
	if ( m_platformState == nullptr || !m_platformState->initialized ) { std::fprintf( stderr, "SaveSystem::Save called before Initialize.\n" ); return false; }
	if ( !IsValidSaveName( name ) || !save.IsValid() || save.length > MAX_SAVE_SIZE ) return false;

	SceSaveDataDirName dirName = {};
	MakeDirectoryName( name, dirName );
	SceSaveDataMount3 mount = {};
	mount.userId = m_platformState->userId;
	mount.dirName = &dirName;
	mount.blocks = SCE_SAVE_DATA_BLOCKS_MIN3;
	mount.systemBlocks = SCE_SAVE_DATA_SYSTEM_BLOCKS_EQUAL_TO_BLOCKS;
	mount.mountMode = SCE_SAVE_DATA_MOUNT_MODE_CREATE2;
	mount.resource = m_platformState->transaction;
	SceSaveDataMountResult mountResult = {};
	int32_t result = sceSaveDataMount3( &mount, &mountResult );
	if ( result < 0 )
	{
		std::fprintf( stderr, "sceSaveDataMount3(SAVE) failed with 0x%08x for user %d; dirName='%s'.\n", static_cast<unsigned int>( result ), static_cast<int>( mount.userId ), dirName.data );
		return false;
	}

	SceSaveDataPrepareParam prepare = {};
	prepare.resource = m_platformState->transaction;
	prepare.prepareMode = SCE_SAVE_DATA_PREPARE_MODE_ENABLE_CANCEL;
	result = sceSaveDataPrepare( &mountResult.mountPoint, &prepare );
	if ( result < 0 ) { std::fprintf( stderr, "sceSaveDataPrepare failed with 0x%08x.\n", static_cast<unsigned int>( result ) ); sceSaveDataUmount2( SCE_SAVE_DATA_UMOUNT_MODE_CANCEL, &mountResult.mountPoint ); return false; }

	char path[256];
	char fileName[128];
	MakeFileName( name, fileName, sizeof( fileName ) );
	std::snprintf( path, sizeof( path ), "%s/%s", mountResult.mountPoint.data, fileName );
	FILE* file = std::fopen( path, "wb" );
	bool success = file != nullptr;
	if ( success && std::fwrite( save.data, 1u, save.length, file ) != save.length ) success = false;
	if ( file != nullptr ) std::fclose( file );

	if ( success )
	{
		SceSaveDataCommitParam commit = {};
		commit.resource = m_platformState->transaction;
		commit.commitMode = SCE_SAVE_DATA_COMMIT_MODE_DEFAULT;
		result = sceSaveDataCommit( &commit );
		if ( result < 0 ) { std::fprintf( stderr, "sceSaveDataCommit failed with 0x%08x.\n", static_cast<unsigned int>( result ) ); success = false; }
	}

	const SceSaveDataUmountMode umountMode = success ? SCE_SAVE_DATA_UMOUNT_MODE_COMMIT : SCE_SAVE_DATA_UMOUNT_MODE_CANCEL;
	const int32_t umountResult = sceSaveDataUmount2( umountMode, &mountResult.mountPoint );
	if ( umountResult < 0 ) { std::fprintf( stderr, "sceSaveDataUmount2 failed with 0x%08x.\n", static_cast<unsigned int>( umountResult ) ); return false; }
	return success;
#else
	(void)save; (void)name; return false;
#endif
}

SaveData::SaveFile SaveData::SaveSystem::Load( const char* name )
{
	SaveFile invalidSave;
#if defined(PLATFORM_WINDOWS)
	if ( m_platformState == nullptr || !m_platformState->initialized )
	{
		std::fprintf( stderr, "SaveSystem::Load called before Initialize.\n" );
		return invalidSave;
	}
	if ( !IsValidSaveName( name ) )
	{
		std::fprintf( stderr, "SaveSystem::Load received an invalid save name.\n" );
		return invalidSave;
	}

	const std::wstring primary = MakePath( m_platformState->saveDirectory, name, L".sav" );
	SaveFile save;
	const FileReadResult primaryResult = ReadSaveFile( primary, save );
	if ( primaryResult == FileReadResult::Valid )
	{
		return save;
	}
	if ( primaryResult == FileReadResult::Corrupt )
	{
		std::fprintf( stderr, "Save '%s' is corrupted; trying its backup.\n", name );
	}

	const std::wstring backup = MakePath( m_platformState->saveDirectory, name, L".bak" );
	const FileReadResult backupResult = ReadSaveFile( backup, save );
	if ( backupResult != FileReadResult::Valid )
	{
		if ( backupResult == FileReadResult::Corrupt )
		{
			std::fprintf( stderr, "Backup for save '%s' is corrupted.\n", name );
		}
		if ( primaryResult == FileReadResult::Error || backupResult == FileReadResult::Error )
		{
			std::fprintf( stderr, "Save '%s' could not be loaded.\n", name );
		}
		return invalidSave;
	}

	const std::wstring restoreTemporary = MakeTemporaryPath( m_platformState->saveDirectory, name );
	if ( !CopyFileW( backup.c_str(), restoreTemporary.c_str(), TRUE ) )
	{
		LogWindowsError( "Restoring save backup", GetLastError() );
		return save;
	}

	if ( !MoveFileExW( restoreTemporary.c_str(), primary.c_str(),
		MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
	{
		LogWindowsError( "Promoting restored save", GetLastError() );
		DeleteTemporaryFile( restoreTemporary );
	}

	return save;
#elif defined(PLATFORM_PROSPERO)
	if ( m_platformState == nullptr || !m_platformState->initialized ) return invalidSave;
	if ( !IsValidSaveName( name ) ) return invalidSave;
	SceSaveDataDirName dirName = {};
	MakeDirectoryName( name, dirName );
	SceSaveDataMount3 mount = {};
	mount.userId = m_platformState->userId;
	mount.dirName = &dirName;
	mount.blocks = SCE_SAVE_DATA_BLOCKS_MIN3;
	mount.systemBlocks = SCE_SAVE_DATA_SYSTEM_BLOCKS_EQUAL_TO_BLOCKS;
	mount.mountMode = SCE_SAVE_DATA_MOUNT_MODE_RDONLY;
	mount.resource = SCE_SAVE_DATA_TRANSACTION_RESOURCE_ID_INVALID;
	SceSaveDataMountResult mountResult = {};
	const int32_t result = sceSaveDataMount3( &mount, &mountResult );
	if ( result < 0 )
	{
		std::fprintf( stderr, "sceSaveDataMount3(LOAD) failed with 0x%08x for user %d; dirName='%s'.\n", static_cast<unsigned int>( result ), static_cast<int>( mount.userId ), dirName.data );
		return invalidSave;
	}

	char path[256];
	char fileName[128];
	MakeFileName( name, fileName, sizeof( fileName ) );
	std::snprintf( path, sizeof( path ), "%s/%s", mountResult.mountPoint.data, fileName );
	FILE* file = std::fopen( path, "rb" );
	if ( file == nullptr ) { sceSaveDataUmount2( SCE_SAVE_DATA_UMOUNT_MODE_DEFAULT, &mountResult.mountPoint ); return invalidSave; }
	std::fseek( file, 0, SEEK_END );
	const long fileSize = std::ftell( file );
	std::rewind( file );
	if ( fileSize <= 0L || static_cast<size_t>( fileSize ) > MAX_SAVE_SIZE ) { std::fclose( file ); sceSaveDataUmount2( SCE_SAVE_DATA_UMOUNT_MODE_DEFAULT, &mountResult.mountPoint ); return invalidSave; }
	byte* data = new ( std::nothrow ) byte[static_cast<size_t>( fileSize )];
	if ( data == nullptr ) { std::fclose( file ); sceSaveDataUmount2( SCE_SAVE_DATA_UMOUNT_MODE_DEFAULT, &mountResult.mountPoint ); return invalidSave; }
	const size_t readSize = std::fread( data, 1u, static_cast<size_t>( fileSize ), file );
	std::fclose( file );
	sceSaveDataUmount2( SCE_SAVE_DATA_UMOUNT_MODE_DEFAULT, &mountResult.mountPoint );
	if ( readSize != static_cast<size_t>( fileSize ) ) { delete[] data; return invalidSave; }
	invalidSave.data = data;
	invalidSave.length = readSize;
	return invalidSave;
#else
	(void)name; return invalidSave;
#endif
}

void SaveData::SaveSystem::Free( SaveFile& save ) const
{
	delete[] save.data;
	save.data = nullptr;
	save.length = 0u;
}
