/* Minimal test helpers */
#ifndef TEST_H
#define TEST_H
#include <stdio.h>

extern int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x); } } while (0)

void testSettings(void);
void testPanel(void);
void testLanguages(void);
void testCover(void);
void testDonut(void);
void testRain(void);
void testData(void);
#endif
