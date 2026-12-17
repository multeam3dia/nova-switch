#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#ifndef NOVA_VERSION
#define NOVA_VERSION "dev"
#endif

static void print_center(u32 row, const char *text)
{
    u32 col = 80 > strlen(text) ? (80 - (u32)strlen(text)) / 2 : 0;
    printf("\x1b[%u;%uH%s", row, col + 1, text);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    consoleInit(NULL);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);

    PadState pad;
    padInitializeDefault(&pad);

    printf("\x1b[2J");
    print_center(10, "NOVA");
    print_center(12, "Nova " NOVA_VERSION);
    print_center(14, "Startbildschirm (Homebrew-Port)");
    print_center(17, "Druecke + zum Beenden");

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 keys = padGetButtonsDown(&pad);
        if (keys & HidNpadButton_Plus)
            break;
        consoleUpdate(NULL);
    }

    consoleExit(NULL);
    return 0;
}
