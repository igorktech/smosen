CC       ?= cc
CFLAGS   ?= -std=c99 -O2 -Wall -Wextra -pedantic
CXXFLAGS ?= -std=c++11 -O2 -Wall -Wextra -pedantic
LDLIBS   ?= -lm
SR       ?= 22050
BUILD    ?= build
CPPFLAGS += -DSYNTH_SAMPLE_RATE=$(SR)

SRC = src/phoneme.c src/nrl.c src/words.c src/text.c src/synth.c src/synth_plan.c src/tts.c
HDR = $(wildcard src/*.h) src/rules.inc
TESTS = api controls plan release stability acoustics
TEST_BINS = $(addprefix $(BUILD)/test_,$(TESTS))
FORMAT_FILES = main.c $(wildcard src/*.c src/*.h tests/*.c tests/*.cpp) src/rules.inc
quote = '$(subst ','"'"',$(1))'
CONTROLS ?=
TEXT  ?= This is smosen, a small text to speech engine. It creates a voice using speech rules and formant synthesis. Four controls let you adjust pitch, speed, mouth, and throat. No neural models or internet connection are needed.

all: $(BUILD)/smosen

$(BUILD):
	mkdir -p $@

$(BUILD)/smosen: main.c $(SRC) $(HDR) FORCE | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) main.c $(SRC) -o $@ $(LDLIBS)

wav: $(BUILD)/smosen
	./$(BUILD)/smosen $(CONTROLS) -- $(call quote,$(value TEXT)) > $(BUILD)/demo.wav

$(addprefix $(BUILD)/test_,api stability): $(BUILD)/%: tests/%.c $(SRC) $(HDR) FORCE | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(SRC) -o $@ $(LDLIBS)

$(addprefix $(BUILD)/test_,acoustics controls release): $(BUILD)/%: tests/%.c $(SRC) $(HDR) FORCE | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(filter-out src/synth.c src/synth_plan.c,$(SRC)) -o $@ $(LDLIBS)

$(BUILD)/test_plan: tests/test_plan.c $(SRC) $(HDR) FORCE | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(filter-out src/synth_plan.c,$(SRC)) -o $@ $(LDLIBS)

$(BUILD)/test_wav: tests/test_wav.c FORCE | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ $(LDLIBS)

check-cli: $(BUILD)/smosen $(BUILD)/test_wav
	sh tests/test_cli.sh ./$(BUILD)/smosen ./$(BUILD)/test_wav

check-bounds: $(SRC) $(HDR) tests/test_bounds.c | $(BUILD)
	@set -e; for ncas in 6 7 8 50; do \
	    $(CC) $(CPPFLAGS) $(CFLAGS) -DSYNTH_NCAS=$$ncas \
	        tests/test_bounds.c $(SRC) -o $(BUILD)/test_bounds $(LDLIBS); \
	    ./$(BUILD)/test_bounds; \
	done

check: check-cli check-bounds $(TEST_BINS)
	@set -e; for test in $(TEST_BINS); do ./$$test; done

check-cpp: tests/test_cpp.cpp $(SRC) $(HDR)
	@set -e; tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' 0 HUP INT TERM; \
	for file in $(SRC); do \
	    $(CC) $(CPPFLAGS) $(CFLAGS) -c "$$file" -o "$$tmp/$$(basename "$${file%.c}").o"; \
	done; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/test_cpp.cpp "$$tmp"/*.o -o "$$tmp/test_cpp" $(LDLIBS); \
	"$$tmp/test_cpp"

check-release:
	@set -e; for sr in 10000 16000 22050 48000; do $(MAKE) check SR=$$sr BUILD=$(BUILD)/$$sr; done

check-sanitize:
	$(MAKE) check BUILD=$(BUILD)/sanitize CFLAGS="-std=c99 -O1 -g -Wall -Wextra -pedantic -fsanitize=address,undefined,float-cast-overflow -fno-omit-frame-pointer"

format:
	clang-format -i $(FORMAT_FILES)

check-format:
	clang-format --dry-run --Werror $(FORMAT_FILES)

check-clangd:
	@set -e; for file in $(filter-out src/words.c,$(filter %.c %.cpp,$(FORMAT_FILES))); do clangd --check="$$file" --log=error; done

clean:
	rm -rf $(BUILD)

FORCE:

.PHONY: all wav check check-cli check-bounds check-cpp check-release check-sanitize format check-format check-clangd clean FORCE
