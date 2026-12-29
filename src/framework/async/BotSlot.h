// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __FRAMEWORK_ASYNC_BOTSLOT_H__
#define __FRAMEWORK_ASYNC_BOTSLOT_H__

/*
===============================================================================

  Which client slot a bot may take (#525).

  A client that leaves frees its slot at once (a bot's in DropClient, a human's
  when its zombie times out), but the game removes its player only at a later
  game tick: ServerClientDisconnect posts EV_Remove, which the tick's
  ServiceEvents runs. A bot begun in the slot before then finds that player in
  ServerClientBegin and takes it over instead of spawning one, and the tick then
  deletes it: a bot slot with no player until the next map change. So a bot
  gets a slot only once a game tick has run since its last client left it
  (Server_SlotPlayerGoneFrame says what that leaves uncovered).

  gameFrame is idAsyncServer::gameFrame: the ticks the map has run, and during a
  tick (game->RunFrame) the number of that tick.

===============================================================================
*/

/*
====================
Server_SlotPlayerGoneFrame

The gameFrame from which a bot may take the slot of a client that leaves it
now: once a game tick has run since. Between ticks, the next tick (number
gameFrame) services the EV_Remove the game posts, and once it has run gameFrame
is one more. Inside tick gameFrame (game->RunFrame) the slot stays out of a
bot's reach for the rest of that tick, where the bot population adds. A kick
from an entity's Think (a bot's spectator timer) comes before the tick's
ServiceEvents, so its player goes with that tick, and the slot is a bot's again
after it (an addbot right after such a kick, as test_inprocess_map_change.py's
re-added bots, still gets it). Not covered, since the engine can't tell where
in a tick a drop ran or whether the game is paused: a drop during or after
the tick's ServiceEvents (an event handler's, the bot population's, a vote's)
is serviced only at the next tick, so a bot added between the two can still
take that player. That bot can come from a console or rcon addbot, or from an
in-game admin's addbot, whose reliable message RunFrame reads right after the
ticks of the same frame. With net_serverZombieTimeout 0, a human kicked there
is freed at the next frame's timeout check and leaves the same window. And a
paused game holds its events (the game's ServiceEvents carries them over), so
the player can outlive any tick count.
====================
*/
inline int Server_SlotPlayerGoneFrame( int gameFrame ) {
	return gameFrame + 1;
}

/*
====================
Server_PickBotSlot

The slot AllocateClientSlotForBot gives a bot: the first slot below slotLimit
(at most the arrays' length) that is free and whose last client's player is
gone (gameFrame at or past its playerGoneFrame; 0 for a slot nobody left on
this map), or -1. Humans pick their slots by their own rules
(ProcessConnectMessage), untouched by this. waitingSlot, if not NULL, gets the
first free slot below slotLimit left out because its player may still be
there, or -1, so a refusal can say why.
====================
*/
inline int Server_PickBotSlot( const bool* slotFree, const int* playerGoneFrame, int slotLimit, int gameFrame, int* waitingSlot ) {
	if ( waitingSlot != NULL ) {
		*waitingSlot = -1;
	}
	for ( int i = 0; i < slotLimit; ++i ) {
		if ( !slotFree[ i ] ) {
			continue;
		}
		if ( gameFrame >= playerGoneFrame[ i ] ) {
			return i;
		}
		if ( waitingSlot != NULL && *waitingSlot < 0 ) {
			*waitingSlot = i;
		}
	}
	return -1;
}

#endif // !__FRAMEWORK_ASYNC_BOTSLOT_H__
