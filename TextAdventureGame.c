#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include "socket.h"
#include "ui.h"
#include "message.c"

// variables for tinkering with
#define MAX_PLAYERS 10 
#define TOTAL_ROUNDS 6
#define STARTING_STAMINA 50 
#define STARTING_WOOD 8
#define STARTING_STONE 10 
#define STARTING_RELIC 2

typedef struct {
  int stamina;
  int wood;
  int stone;
  int relics;
  int bidCache; // 0 = not submitted yet, 1 = wood, 2 = stone, 3 = relic
  int bidAmount; // range is [0, number of stamina they have]
  int attackAction; // 0 = not submitted, 1 = guard, 2 = attack, 3 = skill
  int targetIdx; // the index of the player that is being targetted by the attack
} Player;

Player players[MAX_PLAYERS];
int isServer = 0; // is it main server or player 
int currentRound = 1;

// Enum for each stage of the game
enum Phase{
  CHATTING,
  GATHERING,
  FIGHTING
};

// we got help from mentor sessions on combining username and message, and sending/recieving message between two nodes and correctly quitting the program
// Keep the username in a global so we can access it from the callback
char* username;
int* fd_arr = NULL;
int arr_length = 1;
int running = 1;
int server_socket_fd;

int currState = CHATTING;

char** users;
int numPlayers;
 
int stoneCacheCurr;
int relicCacheCurr;
int woodCacheCurr;


pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// send private message from the server to one specific player
void send_to_player(int playerIdx, const char* msg) {
  // valid player indices are within [0, arr_len - 2] and fd_arr[playerIdx] == -1 means disconnected
  if (playerIdx < 0 || playerIdx >= arr_length - 1 || fd_arr[playerIdx] == -1) {
    return;
  }
  char fullMsg[MAX_MESSAGE_LENGTH];
  snprintf(fullMsg, MAX_MESSAGE_LENGTH, "Server|%s", msg);
  send_message(fd_arr[playerIdx], fullMsg);
}

// if every connected player has submitted a bid returns true, false otherwise
int all_players_bid() {
  int activeCount = 0;
  for (int i = 0; i < arr_length - 1; i++) {
    if (fd_arr[i] != -1) {
      activeCount++;
      if (players[i].bidCache == 0) {
        return 0;
      }
    }
  }
  return activeCount > 0;
}

// Checks that all players have attacked
int all_attacked(){
  int activeCount = 0;
  for (int i = 0; i < arr_length - 1; i++) {
    if (fd_arr[i] != -1 && players[i].stamina > 0) {
      activeCount++;
      if (players[i].attackAction == 0) {
        return 0;
      }
    }
  }
  return activeCount > 0;
}

//Checks if all the players are dead except for one
int check_win(){
  int dead_players = 0;
  int win_idx;

  //Loops through all players, sets win_idx to one that still has stamina
  for(int i = 0; i < arr_length-1; i++){
    if(fd_arr[i] != -1){
      if(players[i].stamina > 0){
        win_idx = i;
      }else{
        dead_players++;
      }
    }
  }

  //Checks if only one player is left, if so returns the index of the winner
  if(dead_players == numPlayers-1){
    return win_idx;
  } else{
    return -1;
  }
}

//Returns the index of a given username/player, returns -1 if invalid username
int get_user_idx(char* username){
  
  for(int i = 0; i < arr_length-1; i++){
    if(strcmp(username, users[i]) == 0){
      return i;
    }
  }

  return -1;
}

// broadcast server msg to all active players
void broadcast_from_server(const char* msg) {
  char fullMsg[MAX_MESSAGE_LENGTH];
  snprintf(fullMsg, MAX_MESSAGE_LENGTH, "Server|%s", msg);
  for (int i = 0; i < arr_length - 1; i++) {
    if (fd_arr[i] != -1) {
      send_message(fd_arr[i], fullMsg);
    }
  }
}

// resolve all bids for current round and send private results
void resolve_round() {
  char* cacheNames[] = {"", "wood", "stone", "relic"};
  int* cachePtrs[] = {NULL, &woodCacheCurr, &stoneCacheCurr, &relicCacheCurr};

  // deduct every player's stamina bet first
  for (int i = 0; i < arr_length - 1; i++) {
    if (fd_arr[i] != -1) {
      players[i].stamina -= players[i].bidAmount;
    }
  }

  // eval each cache (where 1 = wood, 2 = stone, 3 = relic)
  for (int c = 1; c <= 3; c++) {
    int maxBid = -1;
    int winnerIdx = -1;
    int tieCount = 0;

    for (int i = 0; i < arr_length - 1; i++) {
      if (fd_arr[i] != -1 && players[i].bidCache == c) {
        if (players[i].bidAmount > maxBid) {
          maxBid = players[i].bidAmount;
          winnerIdx = i;
          tieCount = 1;
        } else if (players[i].bidAmount == maxBid) {
          tieCount++;
        }
      }
    }

    if (tieCount == 0) {
      continue; // nobody bid on this cache
    }

    // send private results to each player who bid on cache c
    for (int i = 0; i < arr_length - 1; i++) {
      if (fd_arr[i] != -1 && players[i].bidCache == c) {
        char resultMsg[MAX_MESSAGE_LENGTH];
        if (tieCount > 1 && players[i].bidAmount == maxBid) {
          snprintf(resultMsg, MAX_MESSAGE_LENGTH,
                   "Tie on %s! No loot gained. Stamina left: %d",
                   cacheNames[c], players[i].stamina);
        } else if (tieCount == 1 && i == winnerIdx) {
          int loot = 0;
          if (c == 1) {
            loot = 1 + (rand() % 2); // 1-2 wood
          } else if (c == 2) {
            loot = 1 + (rand() % 3); // 1-3 stone
          } else if (c == 3) {
            loot = rand() % 2; // 0 or 1 relic
          }

          // cap loot at remaining material in the cache
          if (loot > *cachePtrs[c]) {
            loot = *cachePtrs[c];
          }
          *cachePtrs[c] -= loot;

          if (c == 1) {
            players[i].wood += loot;
          } else if (c == 2) {
            players[i].stone += loot;
          } else if (c == 3) {
            players[i].relics += loot;
          }

          snprintf(resultMsg, MAX_MESSAGE_LENGTH,
                   "You won %d %s! Stamina left: %d",
                   loot, cacheNames[c], players[i].stamina);
        } else {
          snprintf(resultMsg, MAX_MESSAGE_LENGTH,
                   "Outbid on %s. Stamina left: %d",
                   cacheNames[c], players[i].stamina);
        }
        send_to_player(i, resultMsg);
      }
    }
  }

  // reset bids for next round
  for (int i = 0; i < arr_length - 1; i++) {
    if (fd_arr[i] != -1) {
      players[i].bidCache = 0;
      players[i].bidAmount = 0;
    }
  }

  currentRound++;

  // check if bidding phase is over (when all caches empty or finished all rounds)
  if ((woodCacheCurr <= 0 && stoneCacheCurr <= 0 && relicCacheCurr <= 0) || currentRound > TOTAL_ROUNDS) {
    broadcast_from_server("Bidding phase complete! Ready for combat.");
    currState = FIGHTING;
  } else {
    char roundMsg[MAX_MESSAGE_LENGTH];
    snprintf(roundMsg, MAX_MESSAGE_LENGTH,
             "Round %d - Caches left -> Wood: %d, Stone: %d, Relic: %d",
             currentRound, woodCacheCurr, stoneCacheCurr, relicCacheCurr);
    broadcast_from_server(roundMsg);
  }
}


// This function is run whenever the user hits enter after typing a message
void input_callback(const char* message) {
  if (strcmp(message, ":quit") == 0 || strcmp(message, ":q") == 0) {    
    ui_exit();
    running = 0;

  } else {
    //prints the message on the terminal that typed it.
    ui_display(username, message);

    //checks that there are people to send messages to.
    if(arr_length > 1){
      // Stores the username and the message together into one string.
      char fullMessage [MAX_MESSAGE_LENGTH];
      strcpy(fullMessage, username);
      strcat(fullMessage, "|");
      strcat(fullMessage, message);

      for(int i =0; i < arr_length-1; i++){
        //checks if the connection is still present, then sends the message to all active connections.
        if(fd_arr[i] != -1){
          send_message(fd_arr[i], fullMessage);
        }
      
      }
    }
    
  }
}

// commit and display the battle results
void battle_results(){

  char actionMessage[MAX_MESSAGE_LENGTH];

  for(int i = 0; i < arr_length-1; i++){
    if(players[i].stamina > 0){
      if(players[i].attackAction == 2){
        int damage =0;
        //Check for target guarding and calculate damage
        if (players[players[i].targetIdx].attackAction == 1) {
          damage = ((players[i].stone) - players[players[i].targetIdx].wood);

          if (damage < 0) { // we don't want negative damage to heal opponent!!
            damage = 0;
          }

        } else {
          damage = (players[i].stone);
          
        }

        //apply the damage to the target
        players[players[i].targetIdx].stamina = players[players[i].targetIdx].stamina - damage;

        //check if target died and broadcast results
        if(players[players[i].targetIdx].stamina <= 0){
          snprintf(actionMessage, MAX_MESSAGE_LENGTH, "%s has been defeated by %s", users[players[i].targetIdx], users[i]);
          broadcast_from_server(actionMessage); 

          
          snprintf(actionMessage, MAX_MESSAGE_LENGTH,"You have died. You can no longer attack, but you can still chat and watch the others compete!");
          send_to_player(players[i].targetIdx, actionMessage);
        }else{
          snprintf(actionMessage, MAX_MESSAGE_LENGTH, "%s has been hit by %s's attack! %s lost %d stamina points and has %d stamina remaining.",
                                                        users[players[i].targetIdx], users[i], users[players[i].targetIdx],damage, players[players[i].targetIdx].stamina);
          broadcast_from_server(actionMessage); 
        }


      } else if(players[i].attackAction == 3){
        int skillEffect = 1 + (rand()% 2); // randomizes whether the skill heals(1) or does an AOE attack(2)
        if(skillEffect == 1){
          //heals an amt from 5 to 20 points of stamina in chunks of 5
          int amt_heal = 5 * (1+ (rand() % 4));
          players[i].stamina += amt_heal;

          //broadcast result
          snprintf(actionMessage, MAX_MESSAGE_LENGTH, "%s has healed %d points of stamina! They now have %d points of stamina!", users[i], amt_heal, players[i].stamina);
          broadcast_from_server(actionMessage); 
        }else{
          int numAttacks = 1 + (rand() % (numPlayers/2)); // Finds the number of people that are hit by the skill
          int idx_hit = rand() % numPlayers;
          int damage = 0;

          //Loop until all skill attacks are complete.
          for(int j=0; j < numPlayers/2; j++){
            if (check_win() != -1) {
              break; // stop if only 1 player is left alive
            }

            //checks that the hit index is not the current player
            while(idx_hit == i || players[idx_hit].stamina <= 0){
              idx_hit = rand() % numPlayers;
            }

            //Check for target guarding.
            if(players[idx_hit].attackAction == 1){
              damage = ((players[i].stone/2)-players[idx_hit].wood);

            }else{
              damage = (players[i].stone/2);
              
            }
            
            //takes the damage out of the attacked player's stamina(attacker does 1/2 damage when using skill.
            players[idx_hit].stamina = players[idx_hit].stamina - damage;


            //check if target died and broadcast results
            if(players[idx_hit].stamina <= 0){
              snprintf(actionMessage, MAX_MESSAGE_LENGTH, "%s has been defeated by %s", users[idx_hit], users[i]);
              broadcast_from_server(actionMessage); 

              
              snprintf(actionMessage, MAX_MESSAGE_LENGTH,"You have died. You can no longer attack, but you can still chat and watch the others compete!");
              send_to_player(idx_hit, actionMessage);
            }else{
              snprintf(actionMessage, MAX_MESSAGE_LENGTH, "%s has been hit by %s's skill attack! %s lost %d stamina points and has %d stamina remaining",
                                                           users[idx_hit], users[i], users[idx_hit],damage, players[idx_hit].stamina);
              broadcast_from_server(actionMessage); 
            }
            if(numAttacks > j){
              // chance to hit another player that decreases the more times that players are hit.
              idx_hit = rand() % numPlayers;
            }else{
              break;
            }
            
          }
        }
      }
      players[i].attackAction = 0;
    }
  }

}

// Checks for battle keywords and 
void battle_round(char* message, void* idx){
  int playerIdx = *(int*)idx;
  char target[21];
  char confirmMsg[MAX_MESSAGE_LENGTH];

  pthread_mutex_lock(&lock);
  if(strcmp(message, "chat") == 0){
    broadcast_from_server("Chat has been opened.");
    currState = CHATTING;
  }
  else if (players[playerIdx].attackAction != 0) {
      // already attacked this round
      send_to_player(playerIdx, "You've already moved this round! Waiting for others.");
      pthread_mutex_unlock(&lock);
      return;
  } else if (sscanf(message, "attack %20s", target) == 1) {// if the player attacks
    int targetIdx = get_user_idx(target);
    
    //Check for validity
    if (targetIdx == -1) {
      // invalid target
      send_to_player(playerIdx, "Invalid username. Please input a connected player's username.");
      pthread_mutex_unlock(&lock);
      return;
    } else if (players[targetIdx].stamina <= 0) {
      // dead target
      send_to_player(playerIdx, "That player's already dead! Pick another.");
      pthread_mutex_unlock(&lock);
      return;
    } else {

      players[playerIdx].attackAction = 2;

      players[playerIdx].targetIdx = targetIdx;

      // send confirmation msg
      snprintf(confirmMsg, MAX_MESSAGE_LENGTH,
        "You have attacked: %s.", target);
      send_to_player(playerIdx, confirmMsg);
    }

  } else if(strcmp(message, "guard") == 0){ // if the player guards

    players[playerIdx].attackAction = 1;
    send_to_player(playerIdx, "You have guarded.");

  } else if(strcmp(message, "skill") == 0){ // if the player uses a skill
    if(players[playerIdx].relics > 0){
      players[playerIdx].attackAction = 3;
      snprintf(confirmMsg, MAX_MESSAGE_LENGTH, 
        "You have used a skill, you have %d relics remaining.", --players[playerIdx].relics);
      send_to_player(playerIdx, confirmMsg);

    }else{
      send_to_player(playerIdx, "You have no relics to use");
      pthread_mutex_unlock(&lock);
      return;
    }

  } else {
    send_to_player(playerIdx, "Usage: <attack <username> | guard | skill | chat>");
    pthread_mutex_unlock(&lock);
    return;
  }

  // if all players finished bidding
  if (all_attacked()) {
    battle_results();
  }

  pthread_mutex_unlock(&lock);

}

void bidding_round(char* message, void* idx){
  int playerIdx = *(int*)idx;
  char cacheName[16];
  int amount = -1;

  pthread_mutex_lock(&lock);
  if (sscanf(message, "bid %15s %d", cacheName, &amount) != 2) {
    send_to_player(playerIdx, "Usage: bid <wood|stone|relic> <amount>");
  } else {
    int cacheId = 0;
    int cacheLeft = 0;
    if (strcmp(cacheName, "wood") == 0) {
      cacheId = 1;
      cacheLeft = woodCacheCurr;
    } else if (strcmp(cacheName, "stone") == 0) {
      cacheId = 2;
      cacheLeft = stoneCacheCurr;
    } else if (strcmp(cacheName, "relic") == 0) {
      cacheId = 3;
      cacheLeft = relicCacheCurr;
    }

    if (cacheId == 0) {
      // invalid cache
      send_to_player(playerIdx, "Invalid cache. Choose wood, stone, or relic.");
    } else if (cacheLeft <= 0) {
      // empty cache
      send_to_player(playerIdx, "That cache is empty! Pick another.");
    } else if (players[playerIdx].bidCache != 0) {
      // already bidded
      send_to_player(playerIdx, "You already bid this round! Waiting for others.");
    } else if (amount < 0 || amount > players[playerIdx].stamina) {
      // gave invalid amount to bid
      send_to_player(playerIdx, "Invalid amount. Must be between 0 and your stamina.");
    } else {
      players[playerIdx].bidCache = cacheId;
      players[playerIdx].bidAmount = amount;

      // send confirmation msg
      char confirmMsg[MAX_MESSAGE_LENGTH];
      snprintf(confirmMsg, MAX_MESSAGE_LENGTH,
              "Bid accepted: %d stamina on %s.", amount, cacheName);
      send_to_player(playerIdx, confirmMsg);

      // if all players finished bidding
      if (all_players_bid()) {
        resolve_round();
      }
    }
  }

  pthread_mutex_unlock(&lock);
}

void* readFunc(void* idx){
  char* message;
  char* user;
  
  //read messages while terminal is still running
  while(running){
    //get the message from connection idx
    char* rcvdMessage = receive_message(fd_arr[*(int*)idx]);
    char* sndMessage = NULL;
    //if the message is NULL then the connection is no longer valid. Free the assigned memory and set fd_arr = -1.
    if(rcvdMessage == NULL){
      fd_arr[*(int*)idx] = -1;
      free(rcvdMessage);
      free(sndMessage);
      break; // changed to break so we can return null since receivedmsg is null

    } else if (strcmp(rcvdMessage, "endOfUsers") == 0) {
      //received end marker 
      //free it and skip rest of loop so it doesn't print or broadcast
      free(rcvdMessage);
      continue;
    } else {
      //make a space for the recieved message to be stored in
      sndMessage = malloc(strlen(rcvdMessage)+1);
      strcpy(sndMessage,rcvdMessage);

      //separate the username and message from the recieved message
      user = strsep(&rcvdMessage, "|");
      message = rcvdMessage;

      ui_display(user, message);

      if (isServer && message != NULL /*&& strncmp(message, "bid ", 4) == 0 */ && currState == GATHERING) {
        bidding_round(message, idx);
        free(sndMessage);
        continue;
      } else if(isServer && currState == FIGHTING){
          battle_round(message, idx);

          //Check if any players have won and set state to chatting if so.
          if(check_win() != -1){
            char confirmMsg[MAX_MESSAGE_LENGTH];
            snprintf(confirmMsg, MAX_MESSAGE_LENGTH, "%s has won!", users[check_win()]);
            broadcast_from_server(confirmMsg);
            currState = CHATTING;
          }

          //check if the current state is chatting and jumps out of the fighting loop if so.
          if(currState == CHATTING){
            continue;
          }

          
        
      }else if(currState == CHATTING){
        if(strcmp(message, "start") == 0 || numPlayers == MAX_PLAYERS){
          broadcast_from_server("The game has started!");
          currState = GATHERING;
        } else if(strcmp(message, "exit chat") == 0){
          broadcast_from_server("Chat has been closed.");
          currState = FIGHTING;
        }
        //lock the thread
        pthread_mutex_lock(&lock);
        //Broadcast message to all connections
        for(int i =0; i < arr_length-1; i++){
          if(fd_arr[i] != -1 && fd_arr[i] != fd_arr[*(int*)idx]){
            send_message(fd_arr[i], sndMessage);        
          }
        }
        //unlock thread
        pthread_mutex_unlock(&lock);
      }
    }
      
  }

  return NULL;
}

//A thread function that continually checks for any new terminals that are trying to connect.
void* listenFunc(void* fd){
  while(running){
    //Accept the connection and store the fd
    int other_socket_fd = server_socket_accept(*((int*)fd));

    //Check if the found fd is valid
    if(other_socket_fd == -1){
      continue;
    } else{
      //Recieve the username sent in the first message.
      char* tempStr = receive_message(other_socket_fd);

      //make space in the fd_arr to store the new fd in
      int* tempArr = realloc(fd_arr, sizeof(int)*arr_length);

      //make space in the user_arr to store the new user.
      char** tempUser = realloc(users, sizeof(char*)*arr_length); //resize arr of char* pointers based on pointer size, not string length!

      //Check that the allocation was successful.
      if(tempArr == NULL || tempUser == NULL){
        perror("failed to realloc");
        exit(2);
      }

      //lock thread
      pthread_mutex_lock(&lock);

      // expand fd_arr and users
      fd_arr = tempArr;
      users = tempUser;
      arr_length++;

      //add the new fd to fd_arr
      fd_arr[arr_length-2] = other_socket_fd;

      //add the new username to the users arr.
      users[arr_length-2] = tempStr;

      //unlock thread
      pthread_mutex_unlock(&lock);

      
      //add to player total
      numPlayers++;

      // init player stats
      int pIdx = arr_length - 2;
      if (pIdx < MAX_PLAYERS) {
        players[pIdx].stamina = STARTING_STAMINA;
        players[pIdx].wood = 0;
        players[pIdx].stone = 0;
        players[pIdx].relics = 0;
        players[pIdx].bidCache = 0;
        players[pIdx].bidAmount = 0;
        players[pIdx].attackAction = 0;
        players[pIdx].targetIdx = -1;
      }

      //Broadcast the username of the person who has just connected.
      // And send all connected usernames to the new connection to be displayed
      if(arr_length >= 2){
        char joinMsg[MAX_MESSAGE_LENGTH];
        for(int i = 0; i < arr_length - 2; i++){
          //format connection notices as "user|Connected" so readFunc can split them with "|"
          //[user]: Connected
          snprintf(joinMsg, MAX_MESSAGE_LENGTH, "%s|Connected", tempStr);
          send_message(fd_arr[i], joinMsg);

          snprintf(joinMsg, MAX_MESSAGE_LENGTH, "%s|Connected", users[i]);
          send_message(fd_arr[arr_length-2], joinMsg);
          //ui_display("dfjskf", "Rersr");
        }
      }
      send_message(fd_arr[arr_length-2], "endOfUsers");

      char welcomeMsg[MAX_MESSAGE_LENGTH];
      snprintf(welcomeMsg, MAX_MESSAGE_LENGTH, "Welcome %s! Starting Stamina: %d", tempStr, STARTING_STAMINA);
      send_to_player(arr_length - 2, welcomeMsg);
      

      // create a read message thread
      pthread_t readThread; 
      
      //malloc space for a pointer to idx, then dereference the pointer to adjust the value.
      int* idx_point = malloc(sizeof(int));
      *idx_point = arr_length-2; 
      pthread_create(&readThread, NULL, readFunc, (void *) idx_point);

      

    }
  }

  return NULL;
}




int main(int argc, char** argv) {
  // Make sure the arguments include a username
  if (argc != 2 && argc != 4) {
    fprintf(stderr, "Usage: %s <username> [<peer> <port number>]\n", argv[0]);
    exit(1);
  }

  // Save the username in a global
  username = argv[1];

  char buff[6];

  //If there are 2 args then this must be the main server, so it needs to set up a port and listening thread
  if(argc == 2){
    //Set up a server socket to accept incoming connections
    //open a server socket
    //references: we get this from the poll demo
    unsigned short port = 0;
    server_socket_fd = server_socket_open(&port);
    if (server_socket_fd == -1){
      perror("Server socket was not opened");
      exit(2);
    }
    //start listening for connections
    if(listen(server_socket_fd, 1)) {
        perror("listen failed");
        exit(2);
    }

    // initialize vars and caches
    numPlayers = 0;
    isServer = 1;
    woodCacheCurr = STARTING_WOOD;
    stoneCacheCurr = STARTING_STONE;
    relicCacheCurr = STARTING_RELIC;

    srand(time(NULL));

    // set up listenThread and readThread
    pthread_t listenThread;
    pthread_create(&listenThread, NULL, listenFunc, &server_socket_fd);
    

    //Create a buffer to store the port num of the server
    snprintf(buff, 6, "%u", port);
  }

  // Set up the user interface. The input_callback function will be called
  // each time the user hits enter to send a message.
  ui_init(input_callback);

  // Did the user specify a peer we should connect to?
  if (argc == 4) {
    // Unpack arguments
    char* peer_hostname = argv[2];
    unsigned short peer_port = atoi(argv[3]);

    //Connect to another peer in the chat network
    //connect to the server

    fd_arr = malloc(sizeof(int)*arr_length);
    arr_length++;
    fd_arr[arr_length-2] = socket_connect(peer_hostname,peer_port);
    if(fd_arr[arr_length-2] == -1) {
      perror("Failed to connect");
      exit(EXIT_FAILURE);
    }

    // create a read message thread
    int index = arr_length -2;
    int* idx_point = malloc(sizeof(int)); 
    *idx_point = index;
    pthread_t readThread;
    pthread_create(&readThread, NULL, readFunc, (void *) idx_point);
    send_message(fd_arr[index], username);

  }

  // Once the UI is running, you can use it to display log messages
  if(argc == 2){
    ui_display("Server", "Main server opened. Waiting for players to connect...");
    ui_display("Port number", buff);  
  }
  
  // Run the UI loop. This function only returns once we call ui_stop() somewhere in the program.
  ui_run();

  //free the memory storing fd_arr.
  free(fd_arr);


  return 0;
}