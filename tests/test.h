#pragma once
#include <stdio.h>
#include <string.h>
#include "../src/base.h"
extern int g_ok, g_bad;
#define OK(c, ...) do { if (c) g_ok++; else { g_bad++; printf("FAIL %s:%d: %s ", __FILE__, __LINE__, #c); puts(fmt(" " __VA_ARGS__)); } } while (0)
#define HAS(t, s) OK(strstr(t, s), "-- no \"%s\" in:\n%s", s, t)
#define HASNT(t, s) OK(!strstr(t, s), "-- \"%s\" in:\n%s", s, t)
#define IS(a, b) do { const char *a_ = (a), *b_ = (b); OK(a_ && !strcmp(a_, b_), "\n-- got:\n%s\n-- want:\n%s", a_ ? a_ : "(null)", b_); } while (0)
