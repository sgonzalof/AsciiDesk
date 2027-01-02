/* Runs every test. The ones for the settings write asciidesk.ini next to this program */
#include "test.h"

int checks, failures;

int main(void) {
    testSettings();
    testPanel();
    testLanguages();
    testCover();
    testDonut();
    testRain();
    testData();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
