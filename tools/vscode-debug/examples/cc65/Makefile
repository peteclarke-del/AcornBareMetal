# make        assemble, link and build build/game.ssd
# make bin    only the program, build/game.bin, with symbols for the debugger
BUILD := build

all: $(BUILD)/game.ssd

bin: $(BUILD)/game.bin

$(BUILD)/game.bin: main.s acorn.cfg
	@mkdir -p $(BUILD)
	ca65 -g -o $(BUILD)/main.o main.s
	ld65 -C acorn.cfg --dbgfile $(BUILD)/game.dbg -Ln $(BUILD)/game.lbl -o $@ $(BUILD)/main.o

$(BUILD)/game.ssd: $(BUILD)/game.bin boot.asm
	beebasm -i boot.asm -do $@ -boot Game

clean:
	rm -f $(BUILD)/*

.PHONY: all bin clean
