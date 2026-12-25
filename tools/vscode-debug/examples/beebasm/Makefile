# make        build/game.ssd (the disc), game.bin and game.lbl (labels)
# make bin    build/game.bin, the program alone, with the same labels
BUILD := build

all: $(BUILD)/game.ssd $(BUILD)/game.bin

bin: $(BUILD)/game.bin

$(BUILD)/game.ssd: main.asm
	@mkdir -p $(BUILD)
	beebasm -i main.asm -D DISC=1 -do $@ -boot Game > /dev/null

$(BUILD)/game.bin: main.asm
	@mkdir -p $(BUILD)
	beebasm -i main.asm -D DISC=0 -d -labels $(BUILD)/game.lbl > $(BUILD)/game.lst

clean:
	rm -f $(BUILD)/*

.PHONY: all bin clean
