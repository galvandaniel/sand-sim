include Makefile.common

# Makefile as called by GNUmake to compile sand-sim in a Debian-based environment.
#
# To compile Linux version: make
# To cross-compile Windows version on Linux: make sand-sim.exe

# Linux: Use SDL built-in package config to get compile and linker flags.
$(OUTPUT) debug: CFLAGS += `pkg-config --cflags sdl3`
$(OUTPUT) debug: LDFLAGS += `pkg-config --libs sdl3` -lm

# Windows: When cross-compiling, use MinGW and the SDL-supplied package config files.
$(OUTPUT).exe: CC = x86_64-w64-mingw32-gcc-win32
$(OUTPUT).exe: CFLAGS += `pkg-config --cflags $(SDL_PATH_MINGW)/lib/pkgconfig/sdl3.pc`
$(OUTPUT).exe: LDFLAGS += `pkg-config --libs $(SDL_PATH_MINGW)/lib/pkgconfig/sdl3.pc`

$(OUTPUT): $(OBJS) $(DEPS_OBJS) $(HDRS) $(DEPS_HDRS)
	$(CC) -o $(@) $(OBJS) $(DEPS_OBJS) $(LDFLAGS)
	
debug: $(DEBUG_OBJS) $(DEPS_OBJS) $(HDRS) $(DEPS_HDRS)
	$(CC) -o $(OUTPUT) $(DEBUG_OBJS) $(DEPS_OBJS) $(DEBUG_LDFLAGS)

# Windows version depends on DLLs which must be copied over to root.
$(OUTPUT).exe: $(WIN_OBJS) $(WIN_DEPS_OBJS) $(HDRS) $(DEPS_HDRS)
	$(CC) -o $(@) $(WIN_OBJS) $(WIN_DEPS_OBJS) $(LDFLAGS)
	cp $(SDL_PATH_MINGW)/bin/SDL3.dll .

# Handle different object types with different flags.
%.o: %.c %.h
	$(CC) $(CFLAGS) -o $(@) -c $(<)
%.dep.o: %.c %.h
	$(CC) $(DEPS_CFLAGS) -o $(@) -c $(<)
%.debug.o: %.c
	$(CC) $(DEBUG_CFLAGS) -o $(@) -c $(<)

%.obj: %.c
	$(CC) $(CFLAGS) -o $(@) -c $(<)
%.depobj: %.c
	$(CC) $(DEPS_CFLAGS) -o $(@) -c $(<)

clean:
	rm -rf $(RM_TARGETS)

.PHONY: clean debug
