CC ?= cc
CFLAGS ?= -O2 -g
CFLAGS += -std=c99 -Wall -Wextra -pedantic -D_XOPEN_SOURCE=700
LDLIBS = -lX11 -lm

OBJS = main.o draw.o bmp.o png.o ui.o dialog.o icons.o font.o alloc.o

mspaint: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS) $(LDLIBS)

$(OBJS): paint.h

PREFIX ?= /usr/local

install: mspaint
	install -Dm755 mspaint $(DESTDIR)$(PREFIX)/bin/mspaint

clean:
	rm -f mspaint $(OBJS) tests/unit tests/imgdump tests/xgone tests/mspaint-asan
	rm -rf tests/out

SRCS = $(OBJS:.o=.c)
LIBSRCS = draw.c bmp.c png.c alloc.c
SANFLAGS = -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer

tests/unit: tests/unit.c $(LIBSRCS) paint.h
	$(CC) $(CFLAGS) $(SANFLAGS) -DALLOC_HOOK -I. -o $@ tests/unit.c $(LIBSRCS) -lm

tests/imgdump: tests/imgdump.c $(LIBSRCS) paint.h
	$(CC) $(CFLAGS) -I. -o $@ tests/imgdump.c $(LIBSRCS) -lm

tests/xgone: tests/xgone.c
	$(CC) $(CFLAGS) -o $@ tests/xgone.c -lX11

tests/mspaint-asan: $(SRCS) paint.h
	$(CC) $(CFLAGS) $(SANFLAGS) -DALLOC_HOOK -o $@ $(SRCS) $(LDLIBS)

# unit and format checks, then the GUI scenarios under the sanitizers
test: tests/unit tests/imgdump tests/xgone tests/mspaint-asan
	tests/unit
	tests/formats.sh
	tests/lock.sh
	MSPAINT_BIN=tests/mspaint-asan tests/run.sh

# rewrite tests/ref after an intended change to how the program looks
update-refs: mspaint
	UPDATE=1 tests/run.sh

.PHONY: clean install test update-refs
