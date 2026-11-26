#include "InputSystemAPI.h"

#include <cstdio>
#include <limits>

#if defined(PLATFORM_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <Xinput.h>

#pragma comment(lib, "Xinput.lib")
#elif defined(PLATFORM_PROSPERO)
#include <pad.h>
#include <user_service.h>
#else
#error "InputSystem requires either PLATFORM_WINDOWS or PLATFORM_PROSPERO."
#endif

namespace
{
	constexpr unsigned int GAMEPAD_BUTTON_COUNT = 10;

	uint16_t GetButtonMask( Input::GamepadButtons button )
	{
		const unsigned int buttonIndex = static_cast<unsigned int>( button );
		if ( buttonIndex >= GAMEPAD_BUTTON_COUNT )
		{
			return 0;
		}

		return static_cast<uint16_t>( 1u << buttonIndex );
	}

#if defined(PLATFORM_WINDOWS)
	uint16_t GetXInputButtons( WORD buttons )
	{
		uint16_t result = 0;

		if ( ( buttons & XINPUT_GAMEPAD_Y ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_TOP );
		if ( ( buttons & XINPUT_GAMEPAD_A ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_DOWN );
		if ( ( buttons & XINPUT_GAMEPAD_X ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_LEFT );
		if ( ( buttons & XINPUT_GAMEPAD_B ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_RIGHT );

		if ( ( buttons & XINPUT_GAMEPAD_DPAD_UP ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::DPAD_TOP );
		if ( ( buttons & XINPUT_GAMEPAD_DPAD_DOWN ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::DPAD_DOWN );
		if ( ( buttons & XINPUT_GAMEPAD_DPAD_LEFT ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::DPAD_LEFT );
		if ( ( buttons & XINPUT_GAMEPAD_DPAD_RIGHT ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::DPAD_RIGHT );

		if ( ( buttons & XINPUT_GAMEPAD_LEFT_SHOULDER ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::SHOULDER_LEFT );
		if ( ( buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER ) != 0 )
			result |= GetButtonMask( Input::GamepadButtons::SHOULDER_RIGHT );

		return result;
	}
#elif defined(PLATFORM_PROSPERO)
	uint16_t GetProsperoButtons( uint32_t buttons )
	{
		uint16_t result = 0;
		if ( ( buttons & SCE_PAD_BUTTON_TRIANGLE ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_TOP );
		if ( ( buttons & SCE_PAD_BUTTON_CROSS ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_DOWN );
		if ( ( buttons & SCE_PAD_BUTTON_SQUARE ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_LEFT );
		if ( ( buttons & SCE_PAD_BUTTON_CIRCLE ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::FACE_BUTTON_RIGHT );
		if ( ( buttons & SCE_PAD_BUTTON_UP ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::DPAD_TOP );
		if ( ( buttons & SCE_PAD_BUTTON_DOWN ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::DPAD_DOWN );
		if ( ( buttons & SCE_PAD_BUTTON_LEFT ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::DPAD_LEFT );
		if ( ( buttons & SCE_PAD_BUTTON_RIGHT ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::DPAD_RIGHT );
		if ( ( buttons & SCE_PAD_BUTTON_L1 ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::SHOULDER_LEFT );
		if ( ( buttons & SCE_PAD_BUTTON_R1 ) != 0 ) result |= GetButtonMask( Input::GamepadButtons::SHOULDER_RIGHT );
		return result;
	}
#endif
}

struct InputSystem::PlatformState
{
#if defined(PLATFORM_WINDOWS)
	DWORD controllerIndex;
#elif defined(PLATFORM_PROSPERO)
	SceUserServiceUserId userId;
	int32_t padHandle;
	bool padInitialized;
	bool userInitialized;
#endif
};

InputSystem::InputSystem()
	: m_platformState( new PlatformState() )
	, m_previousButtons( 0 )
	, m_currentButtons( 0 )
	, m_isGamepadConnected( false )
{
#if defined(PLATFORM_WINDOWS)
	m_platformState->controllerIndex = 0;
#elif defined(PLATFORM_PROSPERO)
	m_platformState->userId = SCE_USER_SERVICE_USER_ID_INVALID;
	m_platformState->padHandle = -1;
	m_platformState->padInitialized = false;
	m_platformState->userInitialized = false;

	SceUserServiceInitializeParams userParams = {};
	const int32_t userResult = sceUserServiceInitialize( &userParams );
	if ( userResult < 0 )
	{
		std::fprintf( stderr, "sceUserServiceInitialize failed with 0x%08x.\n", static_cast<unsigned int>( userResult ) );
	}
	else
	{
		m_platformState->userInitialized = true;
		const int32_t initialResult = sceUserServiceGetInitialUser( &m_platformState->userId );
		if ( initialResult < 0 )
		{
			std::fprintf( stderr, "sceUserServiceGetInitialUser failed with 0x%08x.\n", static_cast<unsigned int>( initialResult ) );
		}
	}

	const int padResult = scePadInit();
	if ( padResult < 0 )
	{
		std::fprintf( stderr, "scePadInit failed with 0x%08x.\n", static_cast<unsigned int>( padResult ) );
	}
	else
	{
		m_platformState->padInitialized = true;
		if ( m_platformState->userId != SCE_USER_SERVICE_USER_ID_INVALID )
		{
			m_platformState->padHandle = scePadOpen( m_platformState->userId, SCE_PAD_PORT_TYPE_STANDARD, 0, nullptr );
			if ( m_platformState->padHandle < 0 )
			{
				std::fprintf( stderr, "scePadOpen failed with 0x%08x.\n", static_cast<unsigned int>( m_platformState->padHandle ) );
			}
		}
	}
#endif
}

InputSystem::~InputSystem()
{
	if ( m_isGamepadConnected )
	{
		ApplyVibrationEffect( 0 );
	}
#if defined(PLATFORM_PROSPERO)
	if ( m_platformState->padHandle >= 0 ) scePadClose( m_platformState->padHandle );
	if ( m_platformState->userInitialized ) sceUserServiceTerminate();
#endif
	delete m_platformState;
}

bool InputSystem::QueryGamepadButtonState( Input::GamepadButtons button, Input::InputAction action ) const
{
	const uint16_t buttonMask = GetButtonMask( button );
	if ( buttonMask == 0 ) return false;
	const bool wasPressed = ( m_previousButtons & buttonMask ) != 0;
	const bool isPressed = ( m_currentButtons & buttonMask ) != 0;
	switch ( action )
	{
	case Input::InputAction::BUTTON_HOLD: return isPressed;
	case Input::InputAction::BUTTON_PRESSED: return isPressed && !wasPressed;
	case Input::InputAction::BUTTON_RELEASED: return !isPressed && wasPressed;
	default: return false;
	}
}

bool InputSystem::IsGamepadConnected() const { return m_isGamepadConnected; }

void InputSystem::Update()
{
	m_previousButtons = m_currentButtons;
	m_currentButtons = 0;
	m_isGamepadConnected = false;
#if defined(PLATFORM_WINDOWS)
	XINPUT_STATE state = {};
	const DWORD result = XInputGetState( m_platformState->controllerIndex, &state );
	if ( result == ERROR_SUCCESS )
	{
		m_isGamepadConnected = true;
		m_currentButtons = GetXInputButtons( state.Gamepad.wButtons );
	}
#elif defined(PLATFORM_PROSPERO)
	if ( m_platformState->padHandle >= 0 )
	{
		ScePadData data = {};
		const int result = scePadReadState( m_platformState->padHandle, &data );
		if ( result >= 0 )
		{
			m_isGamepadConnected = data.connected;
			if ( data.connected ) m_currentButtons = GetProsperoButtons( data.buttons );
		}
		else
		{
			std::fprintf( stderr, "scePadReadState failed with 0x%08x.\n", static_cast<unsigned int>( result ) );
		}
	}
#endif
}

void InputSystem::ApplyVibrationEffect( uint32_t motorSpeed )
{
#if defined(PLATFORM_WINDOWS)
	if ( !m_isGamepadConnected ) return;
	const uint32_t limitedSpeed = motorSpeed > ( std::numeric_limits<WORD>::max )() ? ( std::numeric_limits<WORD>::max )() : motorSpeed;
	XINPUT_VIBRATION vibration = {};
	vibration.wLeftMotorSpeed = static_cast<WORD>( limitedSpeed );
	vibration.wRightMotorSpeed = static_cast<WORD>( limitedSpeed );
	XInputSetState( m_platformState->controllerIndex, &vibration );
#elif defined(PLATFORM_PROSPERO)
	if ( m_platformState->padHandle >= 0 )
	{
		const uint32_t limitedSpeed = motorSpeed > 255u ? 255u : motorSpeed;
		ScePadVibrationParam vibration = {};
		vibration.largeMotor = static_cast<uint8_t>( limitedSpeed );
		vibration.smallMotor = static_cast<uint8_t>( limitedSpeed );
		const int result = scePadSetVibration( m_platformState->padHandle, &vibration );
		if ( result < 0 ) std::fprintf( stderr, "scePadSetVibration failed with 0x%08x.\n", static_cast<unsigned int>( result ) );
	}
#else
	(void)motorSpeed;
#endif
}
