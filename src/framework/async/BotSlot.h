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
  gets a slot only once the tick that removes its last client's player has run.

  gameFrame is idAsyncServer::gameFrame: the ticks the map has run, and during a
  tick (game->RunFrame) the number of that tick.

===============================================================================
*/

/*
====================
Server_SlotPlayerGoneFrame

The gameFrame from which the game has removed the player of a client that
leaves its slot now. Between ticks, the next tick (number gameFrame) services
the EV_Remove; once it has run, gameFrame is one more. Inside tick gameFrame the
event may be posted after that tick's ServiceEvents, so the tick after it
services it. A paused game holds its events (the game's ServiceEvents carries
them over), which the engine can't see: the player may then outlive this.
====================
*/
inline int Server_SlotPlayerGoneFrame( int gameFrame, bool insideTick ) {
	return gameFrame + ( insideTick ? 2 : 1 );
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
