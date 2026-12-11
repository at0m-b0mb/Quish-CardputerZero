# Host tests for the engine: no LVGL, no camera, ASan + UBSan.
#
#   make -C tests        run both suites
#
# gk_regression_test.c is Gatekeeper v1.0's own suite, run unchanged against
# the forked engine: if the fork breaks a decision Gatekeeper made, it fails.

CC      ?= cc
CFLAGS  := -std=gnu2x -Wall -Wextra -Werror -O1 -g
CFLAGS  += -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS  += -I ../engine -I ../third_party/quirc -I ../third_party/qrcodegen

ENGINE := ../engine/gk_url.c ../engine/gk_ndef.c ../engine/gk_verdict.c
QUISH  := ../engine/qs_code.c ../engine/qs_decode.c ../engine/qs_web.c
QUIRC  := $(wildcard ../third_party/quirc/*.c)
QRGEN  := ../third_party/qrcodegen/qrcodegen.c
HDR    := $(wildcard ../engine/*.h)

# quirc and qrcodegen are vendored as-is; their warnings are theirs.
TP_CFLAGS := $(filter-out -Werror,$(CFLAGS)) -w

.PHONY: all run clean
all: run

TP_OBJ := $(addprefix tp/,$(notdir $(QUIRC:.c=.o)) qrcodegen.o)
tp/%.o: ../third_party/quirc/%.c
	@mkdir -p tp
	$(CC) $(TP_CFLAGS) -c $< -o $@
tp/qrcodegen.o: $(QRGEN)
	@mkdir -p tp
	$(CC) $(TP_CFLAGS) -c $< -o $@

quish_test: quish_test.c $(ENGINE) $(QUISH) $(HDR) $(TP_OBJ)
	$(CC) $(CFLAGS) quish_test.c $(ENGINE) $(QUISH) $(TP_OBJ) -o $@

gk_regression_test: gk_regression_test.c gk_demo.c $(ENGINE) $(HDR)
	$(CC) $(CFLAGS) gk_regression_test.c gk_demo.c $(ENGINE) -o $@

web_test: web_test.c $(ENGINE) $(QUISH) $(HDR) $(TP_OBJ)
	$(CC) $(CFLAGS) web_test.c $(ENGINE) $(QUISH) $(TP_OBJ) -o $@

theme_test: theme_test.c ../src/view/quish_tokens.h
	$(CC) -std=c11 -Wall -Wextra -Werror theme_test.c -lm -o $@

run: quish_test gk_regression_test theme_test web_test
	./theme_test | tail -1
	./gk_regression_test | tail -1
	./web_test
	./quish_test

clean:
	rm -rf quish_test gk_regression_test theme_test web_test tp *.dSYM
