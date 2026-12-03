H = c_colors.h c_config.h c_coord.h c_defs.h c_extern.h c_includ.h c_project.h c_struct.h generic.h patchlev.h unix2nt.h
O = c_auto.o c_draw.o c_explode.o c_gpr.o c_graphics.o c_main.o c_move.o c_parseopts.o c_project.o c_scores.o
# the game is in the C of 1990 (functions declared without their arguments)
CFLAGS ?= -O2
CFLAGS += -std=gnu89

# under X
cbzone: $O
	$(CC) -o $@ $O -lXt -lXext -lX11 -lm

# on a Linux frame buffer of 8 bits a pixel, without X: c_fb.c in place of c_gpr.c
FO = fb/c_auto.o fb/c_draw.o fb/c_explode.o fb/c_fb.o fb/c_graphics.o fb/c_main.o fb/c_move.o fb/c_parseopts.o fb/c_project.o fb/c_scores.o fb/c_solid.o
cbzone-fb: $(FO)
	$(CC) -o $@ $(FO) -lm

$O: $H
$(FO): $H c_font.h
fb/%.o: %.c
	@mkdir -p fb
	$(CC) $(CFLAGS) -DUSE_FB -c -o $@ $<

clean:
	rm -rf *.o fb cbzone cbzone-fb

# C against vector for the projection (RISC-V with the vector extension)
bench: bench_project.c c_project.c c_project.h
	$(CC) -O2 -o bench_project bench_project.c c_project.c -lm
	./bench_project
