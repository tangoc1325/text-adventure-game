CC := clang
CFLAGS := -g -Wall -Werror -Wno-unused-function -Wno-unused-variable 

all: game

clean:
	rm -f TextAdventureGame

TextAdventureGame: TextAdventureGame.c ui.c ui.h
	$(CC) $(CFLAGS) -o game TextAdventureGame.c ui.c -lform -lncurses -lpthread

zip:
	@echo "Generating TextAdventureGame.zip file..."
	@zip -q -r TextAdventureGame.zip . -x .git/\* .vscode/\* .clang-format .gitignore p2pchat
	@echo "Done."
