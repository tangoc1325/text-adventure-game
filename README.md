# CSC213 Final Project

This is a  terminal-based multiplayer strategy game. 
One terminal is running the main server, and players connect over TCP to gather shared resources (wood, stone, relic) and battle until one player remains.

## Build & Run

How to build:
```
make
```

Start the server:

```
./game <username>
```

Only one person needs to say start to start the game for everyone.\
(Please only start the game with 2 players connected otherwise the game *will* break...)

Connect as a player:

```
./game <username> <hostname> <port>
```

If connecting on your own computer, then `<hostname>` is `localhost`.

Type `:quit` or `:q` at any time to exit.

## Basic Controls

### Lobby

Users are able to chat normally, or they can type `start` to begin gathering.

### Gathering Phase
Up to 6 rounds or until caches hit 0.

Wager stamina on a shared cache. Highest bidder wins random loot. Ties do not give loot.

```
bid <wood | stone | relic> <amount>
``` 

### Combat Phase
`attack <username>` deals stone damage (reduced by target's wood if they guarded).

`guard` blocks incoming damage using your wood.

`skill` spends 1 relic for a 50/50 chance to heal stamina or hit up to half the players for stone / 2 damage.

`chat` / `exit chat` switch between chatting and fighting.

## Example Walkthrough

#### 1. Start server & connect two players (COW and SQUIRREL):

```
$ ./game Host
Server: Main server opened. Waiting for players to connect...
Port number: 54321
```

```
$ ./game COW localhost 54321
Server: Welcome COW! Starting Stamina: 50
SQUIRREL: Connected
```

(COW types start to enter the gathering phase.)

#### 2. Gathering Round:

(COW bids 10 on stone, SQUIRREL bids 5 on stone)

COW's terminal: 

```
> bid stone 10
Server: Bid accepted: 10 stamina on stone.
Server: You won 2 stone! Stamina left: 40
Server: Round 2 - Caches left -> Wood: 8, Stone: 8, Relic: 2
```

SQUIRREL's terminal: 

```
> bid stone 5
Server: Bid accepted: 5 stamina on stone.
Server: Outbid on stone. Stamina left: 45
Server: Round 2 - Caches left -> Wood: 8, Stone: 8, Relic: 2
```

After Round 6 or once all caches are empty, the server outputs 
"Server: Bidding phase complete! Ready for combat."

#### 3. Combat Round. 

Example scenario: COW has 6 stone and attacks SQUIRREL, who has 4 wood and guards.

COW calls `attack SQUIRREL` and receives "Server: You have attacked: SQUIRREL."

SQUIRREL calls `guard` and receives "Server: You have guarded."

The broadcast to all players will look like this:

```
Server: SQUIRREL has been hit by COW's attack! SQUIRREL lost 2 stamina points and has 43 stamina remaining.
```

When a player's stamina reaches 0 or below, the server announces their defeat and declares the last player standing as the winner.

If players want to play again then a new host server needs to be made.