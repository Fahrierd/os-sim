# Xcode kullanmayan ekip arkadaşları için: terminalde `make` yazıp `./ossim` ile çalıştırın.
CFLAGS = -Wall -Wextra -std=c11 -g
SRC    = $(wildcard os-sim/*.c)
HDR    = $(wildcard os-sim/*.h)

ossim: $(SRC) $(HDR)
	$(CC) $(CFLAGS) -o $@ $(SRC)

# Bellek hatalarını yakalayan sürüm
debug: $(SRC) $(HDR)
	$(CC) $(CFLAGS) -fsanitize=address,undefined -o ossim $(SRC)

clean:
	rm -f ossim

.PHONY: debug clean
