all:
	gcc -Iinclude -g src/*.c -o bin/hoimgview -lm -lGL -lglfw -lfreetype

install:
	sudo cp bin/hoimgview /usr/local/bin/
	sudo mkdir -p /usr/local/share/hoimgview/fonts
	sudo cp res/fonts/*.ttf /usr/local/share/hoimgview/fonts/
