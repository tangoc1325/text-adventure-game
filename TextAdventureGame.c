#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "socket.h"
#include "ui.h"
#include "message.c"

// we got help from mentor sessions on combining username and message, and sending/recieving message between two nodes and correctly quitting the program
// Keep the username in a global so we can access it from the callback
char* username;
int* fd_arr = NULL;
int arr_length = 1;
int running = 1;
int server_socket_fd;

// Array to store usernames
char** users = NULL;
int numPlayers;

// Array to store player bid amounts
int* betsArr = NULL;
int stoneCacheCurr;
int relicCacheCurr;
int woodCacheCurr;


pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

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
      continue;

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

      ui_display(user,message);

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
      char** tempUser = realloc(users, strlen(tempStr)*arr_length);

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

      //Broadcast the username of the person who has just connected.
      // And send all connected usernames to the new connection to be displayed
      if(arr_length >= 2){
        for(int i = 0; i < arr_length - 2; i++){
          send_message(fd_arr[i], tempStr);
          send_message(fd_arr[arr_length-2], users[i]);
          //ui_display("dfjskf", "Rersr");
        }
      }
      send_message(fd_arr[arr_length-2], "endOfUsers");
      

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

    //set numplayers to 0
    numPlayers = 0;

    // set up listenThread and readThread
    pthread_t listenThread;
    pthread_create(&listenThread, NULL, listenFunc, &server_socket_fd);
    

    //Create a buffer to store the port num of the server
    snprintf(buff, 6, "%u", port);
}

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
      int* idx_point = &index; 
      pthread_t readThread;
      pthread_create(&readThread, NULL, readFunc, (void *) idx_point);
      send_message(fd_arr[index], username);

  }

  // Set up the user interface. The input_callback function will be called
  // each time the user hits enter to send a message.
  ui_init(input_callback);

  // Once the UI is running, you can use it to display log messages
  if(argc == 2){
    ui_display("Port number", buff);  
  } else{
    //(Currently causing issues with infinite waiting to recieve message(I think), the code works if this section 
    // is commented out)

    //gets all connected usernames from main server and displays them 
    // char* rcvdMessage = receive_message(fd_arr[arr_length-2]);

    // while(strcmp(rcvdMessage, "endOfUsers") != 0){
    //   ui_display(rcvdMessage, "Connected");
    //   rcvdMessage = receive_message(fd_arr[arr_length-2]);
      
    // }
  }
  
  
  // Run the UI loop. This function only returns once we call ui_stop() somewhere in the program.
  ui_run();

  //free the memory storing fd_arr.
  free(fd_arr);


  return 0;
}