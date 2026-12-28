// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __FRAMEWORK_ASYNC_CONNECTGATE_H__
#define __FRAMEWORK_ASYNC_CONNECTGATE_H__

/*
===============================================================================

  Whether the server asks the game about a connect, or answers it itself (#526).

  The game's ServerAllowClient makes room for a human on a server that bots
  fill by kicking a bot, which it finds among the players; when it finds none,
  it lets the human in all the same. A map change removes every player
  (MapShutdown), and the bots get theirs back only once the new map has loaded
  (FinishMapChange's BeginBotClients). A listen host reads connects during the
  load (its pacifier), so a connect read then was let in with no bot leaving,
  and after the load the bots came back beside it: si_maxPlayers + 1 players.

  sessLocal.MapSpawned() is false from the old map's unload until the new map
  has loaded, and FinishMapChange begins the bots right after, with no packet
  read in between. It also stays false after a load fails, which leaves the
  bots in their slots without players while RunFrame reads connects, and after
  a first map start the game denied (no map, and no bots). So a new client is
  let through to ServerAllowClient only while a map is spawned. Until then it
  is told that the server is spawning while a map loads (a listen host's
  pacifier reads connects only then: insideExecuteMapChange), or that it has no
  map, and either way it sends its connect again (idAsyncClient::SetupConnection,
  once a second; ProcessPrintMessage only prints the answer).

===============================================================================
*/

typedef enum {
	SERVER_CONNECT_ASK_GAME,		// the game's ServerAllowClient decides (it may kick a bot to make room)
	SERVER_CONNECT_ANSWER_AGAIN,	// the client holds its slot already (its connectResponse was lost): connectResponse again
	SERVER_CONNECT_SPAWNING,		// "Server is spawning": a map loads; the client sends its connect again
	SERVER_CONNECT_NO_MAP			// "Server has no map": none loads now; the client sends its connect again
} serverConnectAnswer_t;

/*
====================
Server_ConnectAnswer

holdsSlot: the connect is a resend from the client instance that holds a slot
(the same address, port and clientId: ProcessConnectMessage's resendResponse).
Answering it again changes no count, so it is answered during a load as well,
as before. mapSpawned: sessLocal.MapSpawned(). mapLoading:
sessLocal.insideExecuteMapChange, which only says which refusal to give.
====================
*/
inline serverConnectAnswer_t Server_ConnectAnswer( bool holdsSlot, bool mapSpawned, bool mapLoading ) {
	if ( holdsSlot ) {
		return SERVER_CONNECT_ANSWER_AGAIN;
	}
	if ( !mapSpawned ) {
		return mapLoading ? SERVER_CONNECT_SPAWNING : SERVER_CONNECT_NO_MAP;
	}
	return SERVER_CONNECT_ASK_GAME;
}

#endif // !__FRAMEWORK_ASYNC_CONNECTGATE_H__
