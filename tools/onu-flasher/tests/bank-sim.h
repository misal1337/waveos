/* The flash as files, for the tests: SIM_DIR/{run,other}.bin, state, and a power
 * cut after SIM_CUT writes or erases. */
struct dev { FILE *f; int blocks, node; unsigned size; };
static long sim_left = -1;
static char *sim(const char *n) { static char p[4][600]; static int i; i = (i + 1) & 3; snprintf(p[i], 600, "%s/%s", getenv("SIM_DIR"), n); return p[i]; }
static void sim_op(void) { static int init; if (!init) { char *c = getenv("SIM_CUT"); init = 1; if (c) sim_left = atol(c); } if (!sim_left) { fflush(NULL); _exit(77); } if (sim_left > 0) sim_left--; }
static int sim_bad(int node, int b) { char k[16], *e = getenv("SIM_BAD"); if (node != 5 || !e) return 0; snprintf(k, 16, ",%d,", b); return strstr(e, k) != NULL; }
static int dev_open(struct dev *d, const char *name, int rw)
{ int o = !strcmp(name, "image_update"); { char n[40]; snprintf(n, 40, "%s.bin", o ? "other" : !strcmp(name, "image") ? "run" : name); d->f = fopen(sim(n), rw ? "r+b" : "rb"); } d->blocks = 0; if (!d->f) return -1; if (rw && !o) abort(); fseek(d->f, 0, SEEK_END); d->size = ftell(d->f); d->blocks = (d->size + PEB - 1) / PEB; d->node = o ? 5 : 4; return 0; }
static int dev_bad(struct dev *d, int b) { return sim_bad(d->node, b); }
static int dev_erase(struct dev *d, int b)
{ static uint8_t ff[PEB]; sim_op(); if (d->node != 5 || sim_bad(5, b)) abort(); memset(ff, 0xff, PEB); fseek(d->f, (long)b * PEB, SEEK_SET); fwrite(ff, 1, PEB, d->f); return 0; }
static int dev_rw(struct dev *d, int b, void *buf, int wr)
{
	char *e = getenv("SIM_SPOIL");
	if (sim_bad(d->node, b)) abort();
	fseek(d->f, (long)b * PEB, SEEK_SET);
	if (!wr) { size_t n = fread(buf, 1, PEB, d->f); memset((char *)buf + n, 0xff, PEB - n); return n ? 0 : -1; }
	if (d->node != 5) abort();
	{ static uint8_t was[PEB]; fread(was, 1, PEB, d->f); for (int i = 0; i < PEB; i++) if (was[i] != 0xff) abort(); fseek(d->f, (long)b * PEB, SEEK_SET); }
	if (sim_left == 0 || getenv("SIM_CUT") && sim_left == 0) { fwrite(buf, 1, PEB / 2, d->f); }
	sim_op();
	fwrite(buf, 1, PEB, d->f);
	if (e && atoi(e) == b) { fseek(d->f, (long)b * PEB + 5000, SEEK_SET); fputc(0x5a ^ ((char *)buf)[5000], d->f); }
	fflush(d->f);
	return 0;
}
static int number(struct dev *d, uint8_t *buf);
static int running_number(void) { static uint8_t b[PEB]; struct dev d; char *e = getenv("SIM_RUN"); if (e) return atoi(e); return dev_open(&d, "image", 0) ? -1 : number(&d, b); }
int boot_state(void) { FILE *f = fopen(sim("state"), "r"); int c = f ? fgetc(f) : 0; if (f) fclose(f); return c; }
static int running_bank(int mine, int theirs) { FILE *f = fopen(sim("bank"), "r"); int bank = f ? fgetc(f) - '0' : 0; (void)mine; (void)theirs; if (f) fclose(f); return bank; }
static uint8_t *start_name(uint8_t *b); static uint32_t crc(uint32_t c, const uint8_t *p, size_t n);
/* As kerSysSetBootImageState of Ubiquiti's 4.10.3: '0' while it is '1' turns the banks' order round; '5' and '6' put it right. */
int kernel_set(int s) { FILE *f; static uint8_t b[PEB]; struct dev d; int was = boot_state(), mine = running_number(), theirs = dev_open(&d, "image_update", 0) ? -1 : number(&d, b), to = -1; if (d.f) fclose(d.f); sim_op(); if (getenv("SIM_REFUSE")) return 1;
	if (s == was) return 0;
	if (s == '0' && was == '1') to = theirs < mine ? 999 : mine - 1;
	if (s == '5' || s == '6') { if (s - '5' != running_bank(0, 0)) abort(); if (mine < theirs) to = mine - 1; s = '0'; }
	if (to >= 0 && theirs >= 0) { f = fopen(sim("other.bin"), "r+b"); for (int k = 0; k < KEEP; k++) { uint8_t *n; uint32_t c; fseek(f, (long)k * PEB, SEEK_SET); if (fread(b, 1, PEB, f) != PEB || !(n = start_name(b))) continue; n[0x2f] = '0' + to / 100; n[0x30] = '0' + to / 10 % 10; n[0x31] = '0' + to % 10; c = crc(0, n + 0x28, 10); n[0x24] = c >> 24, n[0x25] = c >> 16, n[0x26] = c >> 8, n[0x27] = c; fseek(f, (long)k * PEB, SEEK_SET); fwrite(b, 1, PEB, f); break; } fclose(f); }
	f = fopen(sim("state"), "w"); fputc(s, f); fclose(f); return 0; }
static int room_for(uint32_t len) { (void)len; return !getenv("SIM_FULL"); }
static int marked(int number, char *v, size_t n) { char *e = getenv("SIM_MARK"), w[64]; int k, yes = 0; FILE *f; if (e) return atoi(e) == number;
	f = fopen(sim("marks"), "r"); while (f && fscanf(f, "%d %63s", &k, w) == 2) if (k == number) { yes = strcmp(w, "-") != 0; if (yes && v) snprintf(v, n, "%s", w); } if (f) fclose(f); return yes; }
static void mark(int number, const char *v) { FILE *f = fopen(sim("marks"), "a"); fprintf(f, "%d %s\n", number, v ? v : "-"); fclose(f); }
int bank_info(void)
{
	static uint8_t b[PEB]; struct dev d; int mine = running_number(), theirs = dev_open(&d, "image_update", 0) ? -2 : number(&d, b), st = boot_state(); char l[64] = "", m[64] = ""; FILE *f = fopen(sim("bank"), "r"); int bank = f ? fgetc(f) - '0' : -1;
	marked(mine, l, 64); if (theirs >= 0) marked(theirs, m, 64);
	{ FILE *s = fopen(sim("sec.bin"), "rb"), *o = fopen(sim("spi_flash.bin"), "rb"); printf("SPI %s\n", s ? "sec" : o ? "spi_flash" : "none"); if (s) fclose(s); if (o) fclose(o); }
	printf("DEVICE loco\nBANK %d\nRUNNING %d\nOTHER %d\nSTATE %c\nRUNNING_BASE v4.10.3.3768-cbe\nRUNNING_LOCOOS %s\nOTHER_BASE %s\nOTHER_LOCOOS %s\nDONE\n", bank, mine, theirs, st, l, theirs < 0 ? "" : theirs == 3 ? "v3.1.4.1214" : "v4.10.3.3768-cbe", m);
	return 0;
}
