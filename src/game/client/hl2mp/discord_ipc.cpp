/**
 * @file discord_ipc.cpp
 * @brief Minimal client for Discord's local RPC socket. See discord_ipc.h.
 *
 * Built without the client's precompiled header (see client_hl2mp.vpc).
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#include "discord_ipc.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace
{
	constexpr int MAX_PIPES = 10;	///< Discord uses discord-ipc-0 through -9.
	constexpr size_t HEADER_SIZE = 8;
	constexpr unsigned int MAX_PAYLOAD = 64 * 1024;	///< Anything bigger means we lost sync.

	void PutUInt32LE( unsigned char *p, unsigned int value )
	{
		p[0] = static_cast<unsigned char>( value );
		p[1] = static_cast<unsigned char>( value >> 8 );
		p[2] = static_cast<unsigned char>( value >> 16 );
		p[3] = static_cast<unsigned char>( value >> 24 );
	}

	unsigned int GetUInt32LE( const char *p )
	{
		const unsigned char *u = reinterpret_cast<const unsigned char *>( p );
		return u[0] | ( u[1] << 8 ) | ( u[2] << 16 ) | ( static_cast<unsigned int>( u[3] ) << 24 );
	}
}

CDiscordIPC::CDiscordIPC() :
#ifdef _WIN32
	m_hPipe( INVALID_HANDLE_VALUE ),
#else
	m_iSocket( -1 ),
#endif
	m_bReady( false )
{
}

CDiscordIPC::~CDiscordIPC()
{
	Close();
}

#ifdef _WIN32

bool CDiscordIPC::IsOpen() const
{
	return m_hPipe != INVALID_HANDLE_VALUE;
}

unsigned int CDiscordIPC::GetProcessId()
{
	return static_cast<unsigned int>( ::GetCurrentProcessId() );
}

static void *OpenPipe()
{
	for ( int i = 0; i < MAX_PIPES; i++ )
	{
		char szName[64];
		snprintf( szName, sizeof( szName ), "\\\\?\\pipe\\discord-ipc-%d", i );

		HANDLE hPipe = CreateFileA( szName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr );
		if ( hPipe != INVALID_HANDLE_VALUE )
			return hPipe;
	}
	return INVALID_HANDLE_VALUE;
}

void CDiscordIPC::Close()
{
	if ( m_hPipe != INVALID_HANDLE_VALUE )
	{
		CloseHandle( m_hPipe );
		m_hPipe = INVALID_HANDLE_VALUE;
	}
	m_bReady = false;
	m_ReadBuffer.clear();
}

bool CDiscordIPC::WriteAll( const void *pData, size_t size )
{
	const char *p = static_cast<const char *>( pData );
	while ( size > 0 )
	{
		DWORD written = 0;
		if ( !WriteFile( m_hPipe, p, static_cast<DWORD>( size ), &written, nullptr ) || written == 0 )
			return false;
		p += written;
		size -= written;
	}
	return true;
}

bool CDiscordIPC::ReadAvailable()
{
	for ( ;; )
	{
		DWORD available = 0;
		if ( !PeekNamedPipe( m_hPipe, nullptr, 0, nullptr, &available, nullptr ) )
			return false;	// Discord closed the pipe.
		if ( available == 0 )
			return true;

		char buffer[4096];
		DWORD toRead = available < sizeof( buffer ) ? available : sizeof( buffer );
		DWORD read = 0;
		if ( !ReadFile( m_hPipe, buffer, toRead, &read, nullptr ) || read == 0 )
			return false;
		m_ReadBuffer.append( buffer, read );
	}
}

#else // POSIX

bool CDiscordIPC::IsOpen() const
{
	return m_iSocket != -1;
}

unsigned int CDiscordIPC::GetProcessId()
{
	return static_cast<unsigned int>( getpid() );
}

static int OpenSocket()
{
	const char *pszBase = nullptr;
	for ( const char *pszVar : { "XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP" } )
	{
		pszBase = getenv( pszVar );
		if ( pszBase && *pszBase )
			break;
	}
	if ( !pszBase || !*pszBase )
		pszBase = "/tmp";

	// Native installs, then the Flatpak and Snap sandboxes.
	static const char *const s_Subdirs[] = { "", "app/com.discordapp.Discord/", "snap.discord/" };

	for ( const char *pszSubdir : s_Subdirs )
	{
		for ( int i = 0; i < MAX_PIPES; i++ )
		{
			sockaddr_un addr = {};
			addr.sun_family = AF_UNIX;
			snprintf( addr.sun_path, sizeof( addr.sun_path ), "%s/%sdiscord-ipc-%d", pszBase, pszSubdir, i );

			int iSocket = socket( AF_UNIX, SOCK_STREAM, 0 );
			if ( iSocket == -1 )
				return -1;
			fcntl( iSocket, F_SETFD, FD_CLOEXEC );

			if ( connect( iSocket, reinterpret_cast<sockaddr *>( &addr ), sizeof( addr ) ) == 0 )
				return iSocket;
			close( iSocket );
		}
	}
	return -1;
}

void CDiscordIPC::Close()
{
	if ( m_iSocket != -1 )
	{
		close( m_iSocket );
		m_iSocket = -1;
	}
	m_bReady = false;
	m_ReadBuffer.clear();
}

bool CDiscordIPC::WriteAll( const void *pData, size_t size )
{
	const char *p = static_cast<const char *>( pData );
	while ( size > 0 )
	{
		ssize_t sent = send( m_iSocket, p, size, MSG_NOSIGNAL );
		if ( sent <= 0 )
		{
			if ( sent == -1 && errno == EINTR )
				continue;
			return false;
		}
		p += sent;
		size -= static_cast<size_t>( sent );
	}
	return true;
}

bool CDiscordIPC::ReadAvailable()
{
	for ( ;; )
	{
		char buffer[4096];
		ssize_t got = recv( m_iSocket, buffer, sizeof( buffer ), MSG_DONTWAIT );
		if ( got > 0 )
		{
			m_ReadBuffer.append( buffer, static_cast<size_t>( got ) );
			continue;
		}
		if ( got == 0 )
			return false;	// Discord closed the socket.
		if ( errno == EAGAIN || errno == EWOULDBLOCK )
			return true;
		if ( errno == EINTR )
			continue;
		return false;
	}
}

#endif

bool CDiscordIPC::Connect( const char *pszClientId )
{
	Close();

#ifdef _WIN32
	m_hPipe = OpenPipe();
#else
	m_iSocket = OpenSocket();
#endif
	if ( !IsOpen() )
		return false;

	std::string handshake = "{\"v\":1,\"client_id\":\"";
	handshake += DiscordJsonEscape( pszClientId );
	handshake += "\"}";

	if ( !Send( OP_HANDSHAKE, handshake ) )
	{
		Close();
		return false;
	}
	return true;
}

bool CDiscordIPC::Send( Opcode opcode, const std::string &json )
{
	if ( !IsOpen() )
		return false;

	unsigned char header[HEADER_SIZE];
	PutUInt32LE( header, static_cast<unsigned int>( opcode ) );
	PutUInt32LE( header + 4, static_cast<unsigned int>( json.size() ) );

	// One buffer, so the header and payload go out in a single write.
	std::string message( reinterpret_cast<const char *>( header ), HEADER_SIZE );
	message += json;

	if ( !WriteAll( message.data(), message.size() ) )
	{
		Close();
		return false;
	}
	return true;
}

void CDiscordIPC::Poll()
{
	if ( !IsOpen() )
		return;

	if ( !ReadAvailable() )
	{
		Close();
		return;
	}

	while ( m_ReadBuffer.size() >= HEADER_SIZE )
	{
		unsigned int opcode = GetUInt32LE( m_ReadBuffer.data() );
		unsigned int length = GetUInt32LE( m_ReadBuffer.data() + 4 );
		if ( length > MAX_PAYLOAD )
		{
			Close();
			return;
		}
		if ( m_ReadBuffer.size() < HEADER_SIZE + length )
			break;	// Rest of the frame hasn't arrived yet.

		std::string payload = m_ReadBuffer.substr( HEADER_SIZE, length );
		m_ReadBuffer.erase( 0, HEADER_SIZE + length );

		HandleFrame( opcode, payload );
		if ( !IsOpen() )
			return;
	}
}

void CDiscordIPC::HandleFrame( unsigned int opcode, const std::string &payload )
{
	switch ( opcode )
	{
	case OP_FRAME:
		// The handshake's answer is a READY dispatch. Errors (bad client ID,
		// rate limits) also arrive as frames; there's nothing useful to do
		// with them besides not crashing.
		if ( !m_bReady && payload.find( "\"READY\"" ) != std::string::npos )
			m_bReady = true;
		break;

	case OP_PING:
		Send( OP_PONG, payload );
		break;

	case OP_CLOSE:
		// Discord refused us (usually an invalid client ID) or is shutting down.
		Close();
		break;

	default:
		break;
	}
}

std::string DiscordJsonEscape( const char *psz )
{
	std::string out;
	if ( !psz )
		return out;

	for ( const unsigned char *p = reinterpret_cast<const unsigned char *>( psz ); *p; p++ )
	{
		switch ( *p )
		{
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if ( *p < 0x20 )
			{
				char szEscape[8];
				snprintf( szEscape, sizeof( szEscape ), "\\u%04x", *p );
				out += szEscape;
			}
			else
			{
				out += static_cast<char>( *p );	// UTF-8 passes through.
			}
			break;
		}
	}
	return out;
}
