CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -pedantic
LDLIBS = -larchive -lm
TARGET = heresy-backuper
PREFIX = /usr/local
BINDIR = $(PREFIX)/bin

.PHONY: all debug check clean install

all: CFLAGS += -O2
all: $(TARGET)

debug: CFLAGS += -g -O0
debug: $(TARGET)-debug

$(TARGET): main.c
	$(CC) $(CFLAGS) $< -o $@ $(LDLIBS)

$(TARGET)-debug: main.c
	$(CC) $(CFLAGS) $< -o $@ $(LDLIBS)

unit-tests: CFLAGS += -g
unit-tests: tests/unit.c main.c
	$(CC) $(CFLAGS) $< -o $@ $(LDLIBS)

check: all unit-tests
	./unit-tests
	bats tests

clean:
	rm -fv $(TARGET) $(TARGET)-debug unit-tests

install: all
	install -d $(DESTDIR)$(BINDIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)/$(TARGET)
