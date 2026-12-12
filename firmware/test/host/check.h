#pragma once
#include <stdio.h>
#include <stdlib.h>
static int gb_failures = 0;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); gb_failures++; } } while (0)
#define DONE() do { if (gb_failures) { fprintf(stderr, "%d failure(s)\n", gb_failures); return 1; } puts("OK"); return 0; } while (0)
