// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: BotSlotTest.cpp
Server_PickBotSlot and Server_SlotPlayerGoneFrame (src/framework/async/BotSlot.h),
which keep a bot out of a slot whose last client's player the game has not removed
yet (#525). A connect that kicks a bot frees its slot at once, the game removes the
bot's player only at the next tick, and a console addbot before that tick took the
slot and the departing player with it.
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "BotSlot.h"

#include <cstdio>

// Globals idLib refers to; nothing here calls through them
idCommon * common = NULL;
idSys * sys = NULL;
idDeclManager * declManager = NULL;
idCVar * idCVar::staticVars = NULL;
idCVarSystem * cvarSystem = NULL;
idFileSystem * fileSystem = NULL;

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

static const int SLOTS = 32;	// MAX_ASYNC_CLIENTS

struct slotTable_t {
	bool	free[ SLOTS ];
	int		goneFrame[ SLOTS ];
	slotTable_t() {
		for ( int i = 0; i < SLOTS; i++ ) {
			free[ i ] = false;
			goneFrame[ i ] = 0;
		}
	}
	// a client leaves slot i at gameFrame (between ticks or inside one), as DropClient records it
	void Leave( int i, int gameFrame, bool insideTick ) {
		free[ i ] = true;
		goneFrame[ i ] = Server_SlotPlayerGoneFrame( gameFrame, insideTick );
	}
	int Pick( int slotLimit, int gameFrame, int* waiting ) const {
		return Server_PickBotSlot( free, goneFrame, slotLimit, gameFrame, waiting );
	}
};

static void ExpectPick( const slotTable_t& t, int slotLimit, int gameFrame, int wantSlot, int wantWaiting, const char* what ) {
	int waiting = -2;
	const int slot = t.Pick( slotLimit, gameFrame, &waiting );
	Expect( slot == wantSlot && waiting == wantWaiting,
		va( "%s: slot %d, waiting %d (expected slot %d, waiting %d)", what, slot, waiting, wantSlot, wantWaiting ) );
}

int main() {
	idStr::InitMemory();	// as idLib::Init: an idStr past its base buffer allocates from it

	Expect( Server_SlotPlayerGoneFrame( 100, false ) == 101, "a drop between ticks: the next tick removes the player" );
	Expect( Server_SlotPlayerGoneFrame( 100, true ) == 102, "a drop inside tick 100: tick 101 removes the player" );
	Expect( Server_SlotPlayerGoneFrame( 0, false ) == 1, "a drop during a map load: the new map's first tick" );

	// The issue's case: si_maxPlayers 4, si_privateClients 1, so bots take slots 0-2 (slotLimit 3).
	// Bots fill 0-2; B, in slot 3, came in by kicking the bot in slot 0 between ticks at frame 500.
	{
		slotTable_t t;
		t.Leave( 0, 500, false );
		ExpectPick( t, 3, 500, -1, 0, "addbot before the tick that removes the kicked bot's player (#525)" );
		ExpectPick( t, 3, 501, 0, -1, "addbot once that tick has run" );
		ExpectPick( t, 3, 9000, 0, -1, "addbot much later" );
	}

	// another free slot is taken instead of the one still waiting
	{
		slotTable_t t;
		t.free[ 2 ] = true;	// free since the map started
		t.Leave( 0, 500, false );
		ExpectPick( t, 3, 500, 2, 0, "the first free slot whose player is gone, past one still waiting (named)" );
		t.free[ 2 ] = false;
		t.Leave( 1, 500, false );
		ExpectPick( t, 3, 500, -1, 0, "every free slot waiting: refused, the first named" );
	}

	// a drop inside a tick (the population's kick, a vote) waits for the tick after it
	{
		slotTable_t t;
		t.Leave( 1, 700, true );
		ExpectPick( t, 4, 700, -1, 1, "inside the tick that dropped it" );
		ExpectPick( t, 4, 701, -1, 1, "between that tick and the next" );
		ExpectPick( t, 4, 702, 1, -1, "once the next tick has run" );
	}

	// a slot nobody left on this map (0, as after a map change or Spawn) is free to take at once,
	// even before the map's first tick
	{
		slotTable_t t;
		t.free[ 0 ] = true;
		ExpectPick( t, 3, 0, 0, -1, "a slot nobody left, at the map's first frame" );
		t.Leave( 0, 0, false );
		ExpectPick( t, 3, 0, -1, 0, "a slot left during the map load, before the first tick" );
		ExpectPick( t, 3, 1, 0, -1, "after the first tick" );
	}

	// the limit the game passes (its regular slots) still bounds the search
	{
		slotTable_t t;
		t.free[ 3 ] = true;
		ExpectPick( t, 3, 100, -1, -1, "a free slot at or past the limit is not a bot's" );
		ExpectPick( t, 4, 100, 3, -1, "inside the limit" );
		ExpectPick( t, 0, 100, -1, -1, "no slots" );
		t.Leave( 3, 100, false );
		ExpectPick( t, 3, 100, -1, -1, "a waiting slot past the limit is not named either" );
		Expect( t.Pick( 4, 100, NULL ) == -1 && t.Pick( 4, 101, NULL ) == 3, "waitingSlot may be NULL" );
	}

	// every slot of a full-size server
	{
		slotTable_t t;
		for ( int i = 0; i < SLOTS; i++ ) {
			t.Leave( i, 40 + i, false );
		}
		ExpectPick( t, SLOTS, 40, -1, 0, "all waiting" );
		ExpectPick( t, SLOTS, 41, 0, -1, "slot 0 first" );
		t.free[ 0 ] = false;
		ExpectPick( t, SLOTS, 41, -1, 1, "slot 1 still waiting" );
		ExpectPick( t, SLOTS, 40 + SLOTS, 1, -1, "all gone: the lowest free slot" );
	}

	if ( failures != 0 ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: a bot gets a slot only once the tick that removes its last client's player has run, the first free such slot below the limit\n" );
	return 0;
}
