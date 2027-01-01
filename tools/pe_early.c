// pe_early FILE: puts the Windows (PE) header of an APE program into the first 64 KB.
// Cosmopolitan's linker leaves it just behind them when it packs its loaders. Windows does not mind, but
// LiberNT reads 64 KB (ntos/mm/nt/ntsection.c, MI_HEADER_BUFFER_SIZE) and takes the file for a DOS program.
// The header names everything by its place in the file, so a copy in the unused zeros in front works the same.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { LIMIT = 65536, AT = 0x1000, HEAD = 4096 };
static unsigned char b[LIMIT * 4];
static uint32_t u32(size_t i) { return b[i] | b[i + 1] << 8 | b[i + 2] << 16 | (uint32_t)b[i + 3] << 24; }
static int fail(const char *s) { fprintf(stderr, "pe_early: %s\n", s); return 1; }
int main(int argc, char **argv) {
  FILE *f = argc == 2 ? fopen(argv[1], "r+b") : 0;
  if (!f) return fail("no such file");
  size_t n = fread(b, 1, sizeof b, f), pe, size;
  if (n < 2 * LIMIT || memcmp(b, "MZ", 2)) return fail("not an APE program");
  pe = u32(0x3c);
  if (pe + HEAD > n || memcmp(b + pe, "PE\0\0", 4)) return fail("no PE header");
  size = 24 + (b[pe + 20] | b[pe + 21] << 8) + 40 * (b[pe + 6] | b[pe + 7] << 8);  // with the section table
  if (pe + size <= LIMIT) return 0;
  if (size > HEAD) return fail("the PE header is too large");
  for (size_t i = AT; i < AT + HEAD; i++) if (b[i]) return fail("the place for the PE header is in use");
  unsigned char at[4] = {AT & 255, AT >> 8, 0, 0};
  if (fseek(f, AT, SEEK_SET) || fwrite(b + pe, 1, size, f) != size || fseek(f, 0x3c, SEEK_SET) || fwrite(at, 1, 4, f) != 4 || fclose(f)) return fail("cannot write");
  return 0;
}
