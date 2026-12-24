CFLAGS = -O2 -Wall -Wextra -D_FILE_OFFSET_BITS=64
PROGRAMS = xmas_menu

all: $(PROGRAMS)

install: all
	install -m 755 $(PROGRAMS) /usr/local/bin/

clean:
	rm -f $(PROGRAMS)
