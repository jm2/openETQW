// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: ConnectGateTest.cpp
Server_ConnectAnswer (src/framework/async/ConnectGate.h, #526): a new client is
let through to the game's ServerAllowClient only while a map is spawned, and is
told the server is spawning during a load, or has no map otherwise. During
a map change the bots have no players (MapShutdown removed them, BeginBotClients
gives them new ones once the map has loaded), so ServerAllowClient finds no bot
to kick and lets the client in beside them: a listen host, whose pacifier reads
connects during the load, ended the load with si_maxPlayers + 1 players. A
client that holds its slot already (its connectResponse was lost) is answered
again, as before, during a load as well.
===========================================================================
*/

#include "ConnectGate.h"

#include <cstdio>

static int failures = 0;

static const char* AnswerName( serverConnectAnswer_t answer ) {
	switch ( answer ) {
		case SERVER_CONNECT_ASK_GAME: return "ask the game";
		case SERVER_CONNECT_ANSWER_AGAIN: return "answer again";
		case SERVER_CONNECT_SPAWNING: return "server is spawning";
		case SERVER_CONNECT_NO_MAP: return "server has no map";
	}
	return "?";
}

static void ExpectAnswer( bool holdsSlot, bool mapSpawned, bool mapLoading, serverConnectAnswer_t want, const char* what ) {
	const serverConnectAnswer_t got = Server_ConnectAnswer( holdsSlot, mapSpawned, mapLoading );
	if ( got != want ) {
		std::printf( "FAIL: %s: %s (expected %s)\n", what, AnswerName( got ), AnswerName( want ) );
		failures++;
	}
}

int main() {
	// the issue's case: a listen host loading a map (its pacifier reads the connect) with bots
	// in every slot the game gives out; the bots have no players until the load is done
	ExpectAnswer( false, false, true, SERVER_CONNECT_SPAWNING,
		"a new client during a listen host's map load (#526)" );
	// a server whose load failed has no map, and its bots no players, while RunFrame reads
	// connects (after a denied first map start it has neither): refused too, until a map has
	// loaded, and told so
	ExpectAnswer( false, false, false, SERVER_CONNECT_NO_MAP,
		"a new client while no map is spawned and none loads (a failed load, a denied first map start)" );
	// the pacifier still answers a client that holds its slot (it lost its connectResponse)
	ExpectAnswer( true, false, true, SERVER_CONNECT_ANSWER_AGAIN,
		"a connected client's resend during the load" );
	ExpectAnswer( true, false, false, SERVER_CONNECT_ANSWER_AGAIN,
		"a connected client's resend while no map is spawned" );
	// with a map spawned, nothing changes: the game decides, and a resend is answered again
	ExpectAnswer( false, true, false, SERVER_CONNECT_ASK_GAME,
		"a new client while the map is spawned" );
	ExpectAnswer( true, true, false, SERVER_CONNECT_ANSWER_AGAIN,
		"a connected client's resend while the map is spawned" );

	if ( failures != 0 ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: a new client is let through to ServerAllowClient only while a map is spawned"
		" (refused as spawning during a load, as having no map otherwise);"
		" a client that holds its slot is answered again, during a load as well\n" );
	return 0;
}
