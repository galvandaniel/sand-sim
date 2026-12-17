!include Makefile.common

# Makefile as called by NMAKE to compile sand-sim in Windows.
#
# Call this Makefile inside a developer-enabled Git Bash (`enter_bash.bat`) via
# `nmake`.

# SDL VC implementation depends on Shell32.dll, Windows shell GUI library.
LDFLAGS = $(LDFLAGS) -lShell32

# Must manually add flags below due to lack of pkg-config on Windows.

# Add SDL compiler/linker flags. 
# Note MSVC flag /subsystem to allow substitution of main by WinMain for GUI apps.
CFLAGS = $(CFLAGS) -I$(SDL_PATH_VC)/include
LDFLAGS = $(LDFLAGS) -L$(SDL_PATH_VC)/lib/x64 -lSDL3 -Xlinker /subsystem:Windows

# Windows version depends on SDL DLL which must be copied over to root.
$(OUTPUT).exe: $(WIN_OBJS) $(WIN_DEPS_OBJS) $(HDRS) $(DEPS_HDRS)
	$(CC) -o $(@) $(WIN_OBJS) $(WIN_DEPS_OBJS) $(LDFLAGS)
	cp "$(SDL_PATH_VC)/lib/x64/SDL3.dll" .

debug: $(WIN_DEBUG_OBJS) $(WIN_DEPS_OBJS) $(HDRS) $(DEPS_HDRS)
	$(CC) -o $(OUTPUT).exe $(WIN_DEBUG_OBJS) $(WIN_DEPS_OBJS) $(DEBUG_LDFLAGS)
	cp "$(SDL_PATH_VC)/lib/x64/SDL3.dll" .

.c.obj:
	$(CC) $(CFLAGS) -o $(@) -c $(<)

.c.depobj:
	$(CC) $(DEPS_CFLAGS) -o $(@) -c $(<)

.c.debugobj:
	$(CC) $(DEBUG_CFLAGS) -o $(@) -c $(<)

clean:
	rm -f $(RM_TARGETS)
