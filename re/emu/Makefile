CC ?= cc
all: tts_oracle tran_oracle
tts_oracle: tts_main.c cpu.c win.c cpu.h win.h
	$(CC) -O2 -o $@ tts_main.c cpu.c win.c
tran_oracle: tran_main.c cpu.c win.c cpu.h win.h
	$(CC) -O2 -o $@ tran_main.c cpu.c win.c
clean:
	rm -f tts_oracle tran_oracle
