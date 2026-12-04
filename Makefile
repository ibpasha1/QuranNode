# QuranNode — desktop simulator build.
#
# Builds the portable core (core/) + the SDL HAL (hal/sim) + the harness (sim/)
# into a single native binary you can run on macOS/Linux to iterate the UX. The
# same core/ sources compile unchanged into the ESP32-S3 firmware (firmware/,
# added at M2) against hal/esp32.

BIN      := quran-sim
BUILD    := build

CC       := cc
CXX      := c++
SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
SDL_LIBS   := $(shell pkg-config --libs sdl2)
ST_CFLAGS  := $(shell pkg-config --cflags soundtouch)
ST_LIBS    := $(shell pkg-config --libs soundtouch)

INCLUDES := -Icore -Icore/gfx -Icore/arabic -Icore/quran -Icore/audio -Icore/scene -Ihal
CFLAGS   := -std=c11 -O2 -g -Wall -Wextra -Wno-unused-parameter -MMD -MP $(INCLUDES) $(SDL_CFLAGS)
CXXFLAGS := -std=c++14 -O2 -g -Wall -Wextra -Wno-unused-parameter -MMD -MP $(INCLUDES) $(SDL_CFLAGS) $(ST_CFLAGS)
LDFLAGS  := $(SDL_LIBS) $(ST_LIBS) -lm

# Portable core (compiles for both sim and firmware).
CORE_SRCS := \
  $(wildcard core/*.c) \
  $(wildcard core/gfx/*.c) \
  $(wildcard core/arabic/*.c) \
  $(wildcard core/quran/*.c) \
  $(wildcard core/audio/*.c) \
  $(wildcard core/scene/*.c)

# Simulator = core + SDL HAL (C) + audio HAL (C++) + harness.
SIM_C_SRCS := $(CORE_SRCS) hal/sim/hal_sim.c sim/main.c
SIM_CPP_SRCS := hal/sim/audio_sim.cpp
OBJS := $(patsubst %.c,$(BUILD)/%.o,$(SIM_C_SRCS)) \
        $(patsubst %.cpp,$(BUILD)/%.o,$(SIM_CPP_SRCS))

# Headless frame dumper = core + tools/dump_frame.c (no SDL/audio).
DUMP_SRCS := $(CORE_SRCS) tools/dump_frame.c
DUMP_OBJS := $(patsubst %.c,$(BUILD)/%.o,$(DUMP_SRCS))

.PHONY: all run clean dump loop-test qdb-test hifz-drill-test wbw-test tafsir-test tglearn-test vad-test content-test
all: $(BIN)

# Data-OTA engine: manifest parse, version/missing-file decisions, idempotent
# resumable sync, corrupt/dropped download never half-installs, prefix scoping.
content-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/content_test.c core/quran/content.c core/quran/crc32.c \
	      -o quran-content-test
	./quran-content-test

# Invariants for the generated Quran metadata (global ayah index + page tables).
qdb-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/qdb_test.c core/quran/quran_db.c \
	      -o quran-qdb-test
	./quran-qdb-test

# Pitch-preserving time-stretch: output duration scales 1/tempo, pitch preserved.
wsola-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/wsola_test.c core/audio/wsola.c \
	      -o quran-wsola-test -lm
	./quran-wsola-test

# Reading-coverage engine: dwell crediting, page math, persistence, day rollover.
khatm-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/khatm_test.c core/quran/khatm.c core/quran/qday.c \
	      core/quran/quran_db.c -o quran-khatm-test -lm
	./quran-khatm-test

# Memorization scheduler: tier transitions, intervals, plan, persistence, clock.
hifz-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/hifz_test.c core/quran/hifz.c \
	      core/quran/qday.c core/quran/quran_db.c core/quran/waqf.c \
	      -o quran-hifz-test -lm
	./quran-hifz-test

# Deterministic unit test for the Ayah Loop engine (no SDL/audio).
loop-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/loop_test.c core/audio/player.c \
	      core/quran/timing.c -o quran-loop-test -lm
	./quran-loop-test

# Talqeen drill phase machine: exact phase sequence, sliding connect windows,
# NO/SHAKY branches, peek cap, grade bookkeeping, player restore (no SDL/audio).
hifz-drill-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/hifz_drill_test.c core/quran/hifz_drill.c \
	      core/audio/player.c core/quran/timing.c core/quran/quran_db.c \
	      -o quran-hifz-drill-test -lm
	./quran-hifz-drill-test

# Word-by-word gloss loader (.qwm round-trip) + font_wrap_lines (no SDL/network).
wbw-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/wordmeaning_test.c core/quran/wordmeaning.c \
	      core/gfx/font.c core/gfx/canvas.c core/gfx/qrcodegen.c -o quran-wbw-test -lm
	./quran-wbw-test

# Tafsir Game card generator: quiz/cloze/assemble invariants, distractor
# quality, graceful refusals, kind rotation, over a synthesized .qwm (no
# SDL/network). Prints sample cards for an eyeball pass.
tafsir-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/tafsir_test.c core/quran/tafsirgame.c \
	      core/quran/wordmeaning.c -o quran-tafsir-test -lm
	./quran-tafsir-test

# Tafsir Game learner: box transitions, due scheduling across rollovers, scope
# walk, dual-slot/CRC persistence + torn-write fallback, clock-unknown path.
tglearn-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/tglearn_test.c core/quran/tglearn.c \
	      core/quran/qday.c core/quran/quran_db.c -o quran-tglearn-test -lm
	./quran-tglearn-test

# Mic endpointer: warmup drop, voiced-span detection, preroll/tailpad, auto-stop,
# no-voice give-up, full-buffer, analysis span (no SDL/mic). Pins the field-tuned
# constants extracted from scene_teacher.c.
vad-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/vad_test.c core/audio/voice_activity.c \
	      -o quran-vad-test -lm
	./quran-vad-test

# Live score-follower: streaming online alignment, per-word verdicts, and the
# mid-ayah restart/redo detector, over synthetic tone "words" (no SDL/mic).
recite-live-test:
	$(CC) -std=c11 -O2 $(INCLUDES) tools/recite_live_test.c core/audio/recite.c \
	      -o quran-recite-live-test -lm
	./quran-recite-live-test

# Host-side batch evaluator: replay labeled training WAVs (from the teacher's
# TRAIN mode) through recite_analyze against the real reference + timings.
recite-eval:
	$(CC) -std=c11 -O2 $(INCLUDES) -Ihal/sim/vendor tools/recite_eval.c \
	      core/audio/recite.c -o quran-recite-eval -lm
	@echo "built ./quran-recite-eval"

# Link with the C++ driver (pulls in libc++ for the SoundTouch TU).
$(BIN): $(OBJS)
	$(CXX) $(OBJS) -o $@ $(LDFLAGS)
	@echo "built ./$(BIN)"

# quran-dump has no SDL dependency (uses -Ihal for hal.h only).
quran-dump: $(DUMP_OBJS)
	$(CC) $(DUMP_OBJS) -o $@ -lm
	@echo "built ./quran-dump"

dump: quran-dump

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

run: all
	./$(BIN)

clean:
	rm -rf $(BUILD) $(BIN) quran-dump quran-loop-test quran-qdb-test quran-khatm-test quran-hifz-test quran-hifz-drill-test quran-wbw-test quran-tafsir-test quran-tglearn-test quran-vad-test quran-content-test

# Header-dependency files (generated by -MMD) so header edits trigger rebuilds.
-include $(OBJS:.o=.d) $(DUMP_OBJS:.o=.d)
