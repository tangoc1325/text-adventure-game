CC := clang
CFLAGS := -g -Wall -Werror -Wno-unused-function -Wno-unused-variable 

all: TextAdventureGame

clean:
	rm -f TextAdventureGame

TextAdventureGame: TextAdventureGame.c ui.c ui.h
	$(CC) $(CFLAGS) -o TextAdventureGame TextAdventureGame.c ui.c -lform -lncurses -lpthread

zip:
	@echo "Generating TextAdventureGame.zip file to submit to Gradescope..."
	@zip -q -r TextAdventureGame.zip . -x .git/\* .vscode/\* .clang-format .gitignore p2pchat
	@echo "Done. Please upload TextAdventureGame.zip to Gradescope."
