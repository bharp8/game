/**
 * @file discord_ipc.h
 * @brief Minimal client for Discord's local RPC socket, used for Rich Presence.
 *
 * Discord listens on a named pipe (Windows: \\.\pipe\discord-ipc-N) or a Unix
 * socket (Linux: $XDG_RUNTIME_DIR/discord-ipc-N). Each message is an 8-byte
 * header (opcode, then payload length, both little-endian uint32) followed by
 * a JSON payload. This talks that protocol directly, so the mod needs no
 * third-party library or extra DLL.
 *
 * Everything here is non-blocking and meant to be polled from the main thread.
 * It deliberately includes no engine headers, so its .cpp can include the
 * platform headers without fighting the client's precompiled header.
 *
 * Added for this mod; not part of Valve's Source SDK.
 */

#ifndef DISCORD_IPC_H
#define DISCORD_IPC_H

#include <string>

class CDiscordIPC
{
public:
	enum Opcode
	{
		OP_HANDSHAKE = 0,
		OP_FRAME = 1,
		OP_CLOSE = 2,
		OP_PING = 3,
		OP_PONG = 4,
	};

	CDiscordIPC();
	~CDiscordIPC();

	/// Opens the first Discord socket that answers and sends the handshake.
	/// Returns false if Discord is not running.
	bool Connect( const char *pszClientId );
	void Close();

	bool IsOpen() const;
	/// True once Discord has accepted the handshake; activity can be set.
	bool IsReady() const { return m_bReady; }

	/// Reads whatever Discord has sent, answers pings, and notices the
	/// handshake reply or a disconnect. Call every frame.
	void Poll();

	bool Send( Opcode opcode, const std::string &json );

	static unsigned int GetProcessId();

private:
	bool WriteAll( const void *pData, size_t size );
	/// Reads available bytes into m_ReadBuffer. Returns false on disconnect.
	bool ReadAvailable();
	void HandleFrame( unsigned int opcode, const std::string &payload );

#ifdef _WIN32
	void *m_hPipe;
#else
	int m_iSocket;
#endif
	bool m_bReady;
	std::string m_ReadBuffer;
};

/// Escapes a string for use inside a JSON string literal (quotes not added).
std::string DiscordJsonEscape( const char *psz );

#endif // DISCORD_IPC_H
