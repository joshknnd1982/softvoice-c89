# SVTTS RE notes
Addresses: seg1 code and DGROUP offsets of the April 1995 DLLs unless noted.
## Pipeline (per sentence, 2262)
7d98 sentence bounds | alloc | 2a88 parse | 7df6 stress onsets | 5550 rules |
7f80 | (c1ce dbg) | 894c check | 8532 | a150 | 2808 | 73e6 | ceea | or rec[?]... | c06c | 387c | a038 | b4be x2 | 625e | c1bc(nop) | 73d4 if [685e] | 2b4 alloc wave | 188a gen
## Structs
N (0x28e @ DS:[64aa]): +0 voice,+4 text far,+8 ph,+a st,+c fl,+e cap,+10 count,+12 endpos,+16 sentlen,+1a rec far,+1e cmds,
 settings copied in bf1a (see sv_ctx.h)
V voice (0xa0): +0 hwndNotify +2 hwnd +4 hwo +6 dev +e state +16 marker buf(0xc20) +2a user ptr(phon) +2e mode flags +32 settings(0x6a) +9c N +9e next
Settings S (0x6a, = SvVoiceInfo in svtts.h): +0/+2 lpszVoiceName far ptr (unused) +4 pitch +6 rate +8 gender +a glottal +c voicing +e tone +10 f0style +12 f0range +14 perturb +16 hoarse(unused) +18/1a f0up/f0down +1c diplo(unused) +1e diplo max %/+20 diplo threshold Hz (unused; names from official X40 svtts.h) +22 vfactor +24 articeff +26 articspd +28/2a/2c av/ah/af bias +2e/30/32 av/ah/af speed +34..38 f1..f3bias +3a..3e b1..b3bias +40/42/44/46 F4/B4/F5/B5 +48 octave, +4a name. Order follows the embedded command table (0a44). Presets (36 words): same but +4 octave, +28 speeds before +2e biases
## Tables (DGROUP)
0ba0 names, 0c62 name index, 1108 rules(48x14), 1a0c phtab (107x26), 2502 note F0 table (85), 25ac presets 20x0x48, 2b4c phflags u32x107, 2cf8 bits
31e4 error string far ptrs
Synthesis-side DGROUP data used by src/ (sv_tables.c, re/tools/tables.json; only the reachable part of each):
0234..0a33 clip window (sv_clip_win), 0756 frame length 150/60, 077a gain words (65; indexed by byte offset),
0821..0864 AV/AH dB table (AV 0824, AH 082e; AV index -3..64, AH 0..52), 0874 track->amp code (0..100),
08e2 jitter (257 s8), 0ce6 sine (128), 0e28 style-4 steps (8), 14c4 glottal mix (270x5), 2502 notes (85),
315c glottal wave far ptrs (12, offsets only), 3231 ctype bytes for chars -128..127 (_ctype+1 = 32b1),
4180 noise (2046 words), 5180 F1-3 B [85][16], 5c80 F1-3 C [16], 5ca0 F4/F5/nasal B [48][16], 62a0 its C,
62c0/62e0 tilt B/C. Not used: copyright/version strings (400c "Willow Pond", 4018 "April 22, 1995"; the API
takes them from SVGETVERSIONINFO), phoneme/rule description strings, embedded command and voice names,
error texts, AK past 0x80 (AK targets stay -18..0), C runtime data.

SVTRAN DGROUP used by src/ (sv_trtab.c, re/tools/trtables.json, with the Sep/Oct offsets; Dec 1994 = April):
0010 dictionary starts (28 far ptrs, offsets only), 0080 auto-stress vowels (18 pairs), 00a4 classes (256 words),
02a6 rule starts (28 records, 2nd word), 0316 number patterns (17 x 8 bytes: ptr, len, handler, next; ptr only),
03a6 scale words, 03d4 ones (20), 03fc/0410 tens stressed/unstressed (word ptrs), 0483 _ctype+1 and the bytes
below it for sign-extended chars (kept high chars only; Oct: all, user dictionaries), 0586.. number pattern
strings, 0626 number-token chars and pattern chars, 0656..078c phoneme strings, 06e0 MILLION..QUADRILLION.
Oct spelling table (0316, 128 x {word, len}) used for every build; the Oct user dictionary lookup reads classes
of chars AE..FC at 0000..009C (below: outside DGROUP, 0); for odd chars B7..ED these are the selector
words of the 0010 far pointers, filled in by the loader (file: FFFF, used by src; real value Windows-dependent). Not used: 0000..000f C run-time header, the other
words of those records, 0424..0482 C run-time data (except the 4 start-up bytes), the C run-time messages
(<<NMSG>>, R6000..) and the zero fill from 0a28.
## Helpers
09ee ldiv(signed), 0a88 lmul, 0aba uldiv; 0912 ncalloc; 094e fcalloc
## 387c frame generator
- 17 tracks: struct ptrs at DS:68CE[17] -> {659c,65d8,6614,6650,64ac,64e8,6524,668c,66c8,6704,6740,677c,642c,6468,6560,67f4,67b8}
  track ids from DS:0E38[17]; track+2 = seg3 buffer offset (0x800..0x4800 step 0x400), shadow copies at 63f4..6414
- sliding phoneme window globals: prev 6892/6850(feat)/684e/688c/6890, cur 641a/6420/6424/68f0/6894(frames)/689a(flags)/68fa(class),
  next 68f1/6836/6834/6888/68a8/68c0/6416, next2 686a/6854/686e/68fc/68f2; pprev 64a6/68b6/68f8/68ca
- 54a0 = phoneme class 0..9 (from phtab feat bits)
- DS:0874 byte lookup table; frame +0x18 = pitch
- frame +0x18 after 625e = phase increment F0*2*65536/fs; +0D/+0E glottal wave idx, +0F mix
- original bugs replicated: b63e stale stack locals; tables overread (phflags[255]); DGROUP wrap for AV/AH/DB tabs
- original bugs NOT replicated (heap overruns): 8578 syl_levels with a stress-0 syllable near the end scans over
  PH_END and writes past the block -> here the scan stops in front of PH_END (level 0). Last phrase without end
  marker: next_phrase counts the 0xFF sentinel as a syllable and B244 phrase_segmental reads syl_stress[n+1] ->
  here the syllable block has one extra byte, a second 0xFF.
- original faults NOT replicated (divide by zero, #DE): 1CC5 next_frame divides by frame byte +0A (rate/2 as u8)
  * 2, which is 0 for {rate 512}/{rate 513}/{rate 511%}... -> here 0 reads as 256. 625E sv_modulation computes
  0x10000/modramp at entry and at each {modramp}; {modramp 0} faults (also in every later sentence, modramp is
  per narration) -> here the step is 0x1000000 (> max depth target 652<<8: instant ramp). Audit 2026-12-12:
  every other variable divisor in the core is constant, guarded, or provably nonzero (durations >= 25 ms so
  nfr >= 3; tempo >= 20; tempo sum of durations > 0; into.c k-2 >= 1, gap/cnt checked); native fuzz of all
  numeric embedded commands at edge values plus ~10k random command mixes, all four builds, hit only these two.
## Generator and output
- 188a generator -> sv_synth.c (resumable). Starts at frame index 11 ([c2]+0x140, then +0x20).
- clip table DS:0634 overreads into neighbouring DGROUP; 0A00..0A33 are runtime records (start/done notify) -> c->rt overlay.
  oracle values: a00=0x6918 (V ptr), time=1020, user=0x004F0000; start record written after first 0x2000 bytes.
- 31ba embedded parser -> sv_embed.c; 625e cmd codes 0xAC mod, 0xAE modramp, 0xD2 glot, 0x104 perturb.
- vfactor zero-extended in bf1a. f0style 3/4: 6f96/6d98.
## Other releases (SV_DEC94 / SV_JUL95 / SV_OCT95, see README)
- dll_dec94 Dec 1994: SVTRAN code+DGROUP identical to April (only seg2..30 data differ -> gen_tran.py --variants).
  SVTTS: no SVTIMERCALLBACK (NarratorWndProc ord 27), generator start frame 4 (188A: [c2]+0x80 vs +0x140),
  3000-byte buffers, SVNARRATE queues 2 buffers/sentence; clip table DS:05E4; DS:0942 hwnd, 0946 buffer index, 0948 busy.
  phtab rows 86..93 col 10 differ (syllabics, unused after the rules). No 0A00-style records.
- dll_jul95 Jul 1995 SVTTS: synthesis = April. "@w" = phoneme 107 (parse 2829): num_req at the char after
  "@w", that char dropped, digits skipped, wordsync cmd 0x334 attached to next phoneme. {usync}=0x352 numeric,
  allsyncs -> 0x35C. phtab/phflags gain a row for 107 (overread rows shift). Records at DS:09E2 (0x3E8 once, 0x3EA
  per sentence after its first buffer), busy 0A20, buffer index 0A24 (WndProc 0075: 1,2,1,... reset 1 per sentence).
  SvSetSpeakingMode: bitmask, 0 invalid, bit1 = word mode.
- dll_oct95 Oct 1995 SVTTS: as July plus sv_dur.c 30% L/W/Y-after-obstruent rule removed (73E6 -> 782C), velar
  locus switch (8A50 -> 8E72) adds AX=AH, IX=IH, UL=L; f0style "natural"; SVWARP (handle -> voice ptr), SVTTS
  (chunked SvTextToPhon + SvNarrate); error texts 7018..7021; localtime() month/year 0..9999 check (never fires).
- Oct SVWARP (ord 27, D29E, 1 arg): CAD0 handle check (0 = valid) -> DX:AX = DS:hSpeech, else 0L. Only user is
  SVTRAN (speech block for the user dictionary at +16). Not ported: sv_text_to_phonemes_voice takes SvVoice*.
- Oct SVTTS (ord 28, D58C, Pascal, 28 bytes): (hSpeech, text, LPSTR far *outPh, DWORD far *outLen, word w,
  DWORD trFlags, DWORD narrFlags, DWORD unused). Loop: fcalloc((strlen(text)+10)*k), k = 3 (6 if trFlags&4),
  k += 2 after a 0xFFFFFFFF result; buffers kept in static {ptr,size} table DS:6822 (8 bytes each, no bound
  check); SVTRAN.2(text, buf, size, trFlags, DS:hSpeech). 0 -> done; 1B5A -> free all, return 1B5A; other ~n ->
  text += n, next chunk (~0 keeps an empty chunk and retries bigger). Then frealloc chunk 0 and strcat the rest
  (each freed), narrFlags |= 0x40000000, 0x20000000 iff trFlags&0x80, SVNARRATE(hSpeech, ph, w, narrFlags, 0L).
  SVNARRATE sets 0x20000000 unless 0x40000000; NarratorWndProc (0153) ffrees +A6 at the end unless 0x20000000,
  so SVTTS phonemes are freed by the engine, or with 0x80 returned in *outPh/*outLen (strlen) and never freed
  (DLL sub-heap). D2CC between them is not new: = April CEEA (sv_tempo), called after 782C in 2676.
  Not ported: = sv_speak() (translate with growing buffer, then sv_narrate); no synthesis or translation change.
- Sep 1995 SVTRAN (SVTEXTTOPHON 08AA): dictionary/number code = April; DGROUP = April + "?" at 0586 (later
  offsets +2). Main loop: flags 0x2 stress-all (was 0x1, also auto-stress 129C), 0x8 " @w<ltoa(word offset)> "
  before each word (not before "{{"/"x{{" unless 0x10; cut position = last char of the marker), 0x10 skips
  pass_embedded. Letter rules (13F0): state = 4 | 8 if '.'/'?' in the phonemes | 2/1 (` or \); a 1-char result
  for text "?" is replaced by DS:0586 "?" unless flag 0x40. Marker overflow returns prev cur - prev wstart and
  cuts at the previous word (first word: uninitialised [bp-0E]/[bp-1C]).
- Oct 1995 SVTRAN (SVTEXTTOPHON 1B30, 5 args: + hSpeech): DGROUP rearranged (ctype 0483 -> 0643, number tables
  +0200, patterns 0516, strings at 0A92..0C78, see trtables.json; spell table 0316: 128 x {word, len}). hSpeech != 0 ->
  SVTTS.27(hSpeech) = speech block, user dictionary at +16 (else error 1B61). Tr+0 is a text pointer kept in step
  with cur by the dictionaries, numbers and letter rules (not pass_embedded / main word start). Flag 0x4: copy
  keeps "]", per word spell (2FA4: table word, '.'+digit POINT A92, '.'+non-space DAA5T A9A, '?'+space/end ". "
  88E, ", " at the word end, chars >= 80 never consumed -> loops to overflow), no auto-stress. Kept high chars
  + C1 C9 CD D1 D3 DA E1 E9 ED F1 F3 FA FC. Overflow returns ~(word offset). Inline ctype lookups with cbw
  (pass_embedded tolower, spell, user dictionary) read the 128 bytes below ctype; C runtime start-up sets
  0426/0428=FF, 042B=4, 0430=1 (Oct 0626..); April's tolower (014A) is sign-extended too.
- Oct user dictionary: SVLOADUSERDICTIONARY(hSpeech, path) 183A: fopen "rb", "SVXF", 5 dwords skipped, count,
  size, 28 dword offsets, calloc(size+1) data (near). Lookup 4C7E (before the built-in dictionary): section by
  class (letter: c-'A', digit 26, other 27); records [L][K][F] K chars, L-K phonemes, next = data + L; F&2 entry
  (else data[0]==0 ends), F&1 compare with the caller's text; prev char a letter -> stop; match needs a non-letter
  after K chars (else next record); letter sections stop when toupper(entry) > toupper(text) at the mismatch.
  Match: strncat L-K, op += L-K, cur += K, state 2, then again at the new position. SVUNLOAD 1AC0 frees +8E.
## 8000 Hz mode (sv_set_sample_rate)
- N+26 (sample rate) is only ever set to 0x2B11 (BF59; Dec94 N+24, Jul/Oct N+20). Its readers: generator frame
  length/ms (1CFC/1D6C), F0 phase increment (644F), and 4CE9 in the frame code: if == 0x1F40, F1..F3, B1..B3,
  the F4/F5/B4/B5 smoothing locals (bp-1A/1E/22/26, scaled in place, so they grow 11/8 per frame), K1 and Q1
  become x*11>>3 (32-bit) before quantization. No separate 8 kHz tables exist; the 11025 Hz tables are reused.
- Oracle: patch the immediate (file offsets April C29C, Dec BFDC, Jul BC48, Oct C6CC) to 401F (test/variants.sh).
- 1917..19C2 (fixed per-gender F4/F5/tilt coefficients, 11025 Hz values) is unreachable (jmp at 1914); not ported.
## Voice info (C1E0 preset loader, C35A copy)
- cbSize == 0x6A: C1E0 strncpy name (0x20) to +4A, [+69]=0, +00/+02 = far ptr to +4A; C35A copies 0x35 words.
  Other sizes: fields +04..+48 only. SVGETVOICEINFO(h, idx 0..19|0xFF, lp, cb); SVSETVOICEINFO(h, lp, cb) calls
  SVSETPITCH, RATE, GLOTTALSOURCE, F0PERTURB, F0RANGE, F0STYLE (stop at the first error -> 1B62), then C35A.
