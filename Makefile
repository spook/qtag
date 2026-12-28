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
CLI      = qtag-cli
CLISRC   = cli/qtag-cli.c src/xmp.c src/kind.c src/heif.c src/tagname.c src/fuzzydate.c
PREFIX  ?= /usr/local

all: $(BIN) $(CLI)

$(BIN): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

# The command-line tool for other programs: GLib and nothing else, so it can go on a server.
$(CLI): $(CLISRC) $(wildcard src/*.h)
	$(CC) $(CFLAGS) -Isrc $(shell pkg-config --cflags glib-2.0) $(LDFLAGS) -o $@ $(CLISRC) $(shell pkg-config --libs glib-2.0)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) $(GTKC) -MMD -MP -c -o $@ $<

build:
	mkdir -p build

# Unit test helper: xmp round trip, no GUI needed.
build/xmp_test: t/xmp_test.c src/xmp.c src/kind.c src/heif.c src/retag.c src/tagname.c src/fuzzydate.c src/media.c src/jpeg.c src/index.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/xmp_test.c src/xmp.c src/kind.c src/heif.c src/retag.c src/tagname.c src/fuzzydate.c src/media.c src/jpeg.c src/index.c $(GTKL) -ljpeg -lm

# Unit test helper: tag names, vocabulary, tag cache file.
build/unit_test: t/unit_test.c src/fuzzydate.c src/tagname.c src/vocab.c src/tagfile.c src/layout.c src/index.c src/policy.c src/state.c src/naming.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/unit_test.c src/fuzzydate.c src/tagname.c src/vocab.c src/tagfile.c src/layout.c src/index.c src/policy.c src/state.c src/naming.c $(GTKL)

# Unit test helper: lossless rotation driver.
build/media_test: t/media_test.c src/kind.c src/media.c src/jpeg.c src/index.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/media_test.c src/kind.c src/media.c src/jpeg.c src/index.c $(GTKL) -ljpeg -lm

build/orient_test: t/orient_test.c src/orient.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/orient_test.c src/orient.c $(GTKL) -ljpeg

# Unit test helper: levels + white balance.
build/fix_test: t/fix_test.c src/fix.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/fix_test.c src/fix.c $(GTKL) -ljpeg

# Unit test helper: picture key and hash.
build/dedupe_test: t/dedupe_test.c src/dedupe.c src/index.c src/scan.c src/kind.c src/media.c src/jpeg.c src/xmp.c src/heif.c src/retag.c src/tagname.c src/fuzzydate.c src/policy.c | build
	$(CC) $(CFLAGS) $(GTKC) -o $@ t/dedupe_test.c src/dedupe.c src/index.c src/scan.c src/kind.c src/media.c src/jpeg.c src/xmp.c src/heif.c src/retag.c src/tagname.c src/fuzzydate.c src/policy.c $(GTKL) -ljpeg -lm

test: $(BIN) $(CLI) build/xmp_test build/unit_test build/orient_test build/fix_test build/media_test build/dedupe_test
	prove -v t/

# Format the sources: split strings after embedded newlines, then clang-format (~/.clang-format)
tidy:
	perl tools/tidy-c.pl

# RPM package (Fedora, RHEL, openSUSE): build/rpm/RPMS/ARCH/qtag-VERSION-1.ARCH.rpm; needs rpmbuild
rpm:
	perl tools/make-rpm.pl

# Debian package: build/qtag_VERSION_ARCH.deb, dependencies found by dpkg-shlibdeps
deb: $(BIN) $(CLI)
	perl tools/make-deb.pl

install: $(BIN) $(CLI)
	install -D -m 755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)
	install -D -m 755 $(CLI) $(DESTDIR)$(PREFIX)/bin/$(CLI)
	install -D -m 644 data/qtag.desktop $(DESTDIR)$(PREFIX)/share/applications/qtag.desktop
	install -D -m 644 data/qtag.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/qtag.svg
	install -D -m 644 doc/qtag.1 $(DESTDIR)$(PREFIX)/share/man/man1/qtag.1
	install -D -m 644 doc/qtag-cli.1 $(DESTDIR)$(PREFIX)/share/man/man1/qtag-cli.1
	install -D -m 644 doc/qtag.cfg.5 $(DESTDIR)$(PREFIX)/share/man/man5/qtag.cfg.5

clean:
	rm -rf build $(BIN) $(CLI)

-include $(OBJ:.o=.d)
.PHONY: all test tidy rpm deb install clean
