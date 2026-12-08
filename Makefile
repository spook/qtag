# qtag Makefile
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wshadow -Wno-unused-parameter
GTK      = gtk+-3.0 gstreamer-1.0
GTKC     = $(shell pkg-config --cflags $(GTK))
GTKL     = $(shell pkg-config --libs $(GTK))
LDLIBS   = $(GTKL) -ljpeg -lpthread -lm

SRC      = $(wildcard src/*.c)
OBJ      = $(SRC:src/%.c=build/%.o)
BIN      = qtag
PREFIX  ?= /usr/local

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) $(GTKC) -MMD -MP -c -o $@ $<

build:
	mkdir -p build

# Unit test helper: xmp round trip, no GUI needed.
build/xmp_test: t/xmp_test.c src/xmp.c src/retag.c src/tagname.c src/media.c src/jpeg.c src/index.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/xmp_test.c src/xmp.c src/retag.c src/tagname.c src/media.c src/jpeg.c src/index.c $(GTKL) -ljpeg -lm

# Unit test helper: tag names, vocabulary, tag cache file.
build/unit_test: t/unit_test.c src/tagname.c src/vocab.c src/tagfile.c src/layout.c src/index.c src/policy.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/unit_test.c src/tagname.c src/vocab.c src/tagfile.c src/layout.c src/index.c src/policy.c $(GTKL)

# Unit test helper: lossless rotation driver.
build/orient_test: t/orient_test.c src/orient.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/orient_test.c src/orient.c $(GTKL) -ljpeg

# Unit test helper: levels + white balance.
build/fix_test: t/fix_test.c src/fix.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/fix_test.c src/fix.c $(GTKL) -ljpeg

test: $(BIN) build/xmp_test build/unit_test build/orient_test build/fix_test
	prove -v t/

# Format the sources: split strings after embedded newlines, then clang-format (~/.clang-format)
tidy:
	perl tools/tidy-c.pl

# Debian package: build/qtag_VERSION_ARCH.deb, dependencies found by dpkg-shlibdeps
deb: $(BIN)
	perl tools/make-deb.pl

install: $(BIN)
	install -D -m 755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)
	install -D -m 755 data/qtag-open $(DESTDIR)$(PREFIX)/bin/qtag-open
	install -D -m 644 data/qtag.desktop $(DESTDIR)$(PREFIX)/share/applications/qtag.desktop
	install -D -m 644 data/qtag.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/qtag.svg

clean:
	rm -rf build $(BIN)

-include $(OBJ:.o=.d)
.PHONY: all test tidy deb install clean
