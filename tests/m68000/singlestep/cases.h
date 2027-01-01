// Private little-endian interchange with prepare.py and compare.py.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BusSize = 1 << 24, PageBytes = 4096, PageCount = BusSize / PageBytes };
enum { UserStack = 15, SupervisorStack, Status, ProgramCounter, RegisterCount };
static uint32_t initial[RegisterCount], expected[RegisterCount], actual[RegisterCount];
static uint32_t firstVector;
static uint8_t *ram;
static uint8_t wanted[BusSize];
static unsigned pages[PageCount], pageCount;
static uint8_t touched[PageCount];

void SstTouchPage(unsigned address) {
    unsigned page = (address % BusSize) / PageBytes;
    if(!touched[page]) {
        touched[page] = 1;
        pages[pageCount++] = page;
    }
}

static void ReadState(FILE *file, uint32_t *registers, int seed) {
    uint32_t count;
    if(fread(registers, sizeof(uint32_t), RegisterCount, file) != RegisterCount ||
       fread(&count, sizeof(count), 1, file) != 1) {
        abort();
    }
    for(unsigned index = 0; index < count; index++) {
        uint32_t address;
        if(fread(&address, sizeof(address), 1, file) != 1 || address >= BusSize) {
            abort();
        }
        int value = fgetc(file);
        if(value == EOF) {
            abort();
        }
        SstTouchPage(address);
        wanted[address] = value;
        if(seed) {
            ram[address] = value;
        }
    }
}

static void RunCases(void (*step)(void)) {
    FILE *input = fopen(getenv("SST_INPUT"), "rb");
    FILE *output = fopen(getenv("SST_OUTPUT"), "wb");
    if(!input || !output) {
        abort();
    }
    if(!ram) {
        ram = (uint8_t *)calloc(BusSize, 1);
    }
    const char *changes = getenv("SST_CHANGES");
    FILE *delta = changes ? fopen(changes, "wb") : NULL;
    if(changes && !delta) {
        abort();
    }
    int next;
    while((next = fgetc(input)) != EOF) {
        ungetc(next, input);
        ReadState(input, initial, 1);
        ReadState(input, expected, 0);
        firstVector = 0;
        step();
        uint32_t detail[4] = {firstVector, BusSize, 0, 0};
        uint32_t count = 0;
        while(pageCount) {
            unsigned page = pages[--pageCount];
            unsigned base = page * PageBytes;
            if(memcmp(ram + base, wanted + base, PageBytes)) {
                for(unsigned address = base; address < base + PageBytes; address++) {
                    if(ram[address] == wanted[address]) {
                        continue;
                    }
                    if(delta) {
                        count++;
                        uint32_t entry = (address << 8) | ram[address];
                        if(fwrite(&entry, 4, 1, delta) != 1) {
                            abort();
                        }
                    }
                    if(address < detail[1]) {
                        detail[1] = address;
                        detail[2] = wanted[address];
                        detail[3] = ram[address];
                        if(!delta) {
                            break;
                        }
                    }
                }
            }
            memset(ram + base, 0, PageBytes);
            memset(wanted + base, 0, PageBytes);
            touched[page] = 0;
        }
        // Keep the lowest differing byte pair for the corpus report while
        // the semantic evaluator reads all address/value pairs separately.
        if(delta) {
            detail[3] |= detail[2] << 8;
            detail[2] = count;
        }
        if(fwrite(expected, 4, RegisterCount, output) != RegisterCount ||
           fwrite(actual, 4, RegisterCount, output) != RegisterCount ||
           fwrite(detail, 4, 4, output) != 4) {
            abort();
        }
    }
    if(ferror(input) || fclose(output)) {
        abort();
    }
    if(delta && fclose(delta)) {
        abort();
    }
    fclose(input);
}
