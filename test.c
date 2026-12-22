#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "ltr303.h"
#include "thread.h"

#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Tar bort mellanslag och tabbar i början av texten.
static char *skip_spaces(char *text)
{
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    return text;
}

// Översätter gain-värdet som användaren skriver till sensorns registerkod.
static int gain_factor_to_code(long factor, uint8_t *code)
{
    switch (factor) {
    case 1:  *code = 0; return 0;
    case 2:  *code = 1; return 0;
    case 4:  *code = 2; return 0;
    case 8:  *code = 3; return 0;
    case 48: *code = 6; return 0;
    case 96: *code = 7; return 0;
    default: return -1;
    }
}

// Tolkar ett kommando som användaren har skrivit.
static void handle_command(char *line)
{
    // Hoppa över eventuella mellanslag innan kommandot börjar.
    char *cursor = skip_spaces(line);
    if (*cursor == '\0') {
        return;
    }

    // q avslutar programmet, men bara om det inte står extra text efter q.
    if (*cursor == 'q' || *cursor == 'Q') {
        if (*skip_spaces(cursor + 1) == '\0') {
            workers_request_stop();
        } else {
            puts("Ogiltigt kommando. Använd g <gain> eller q.");
        }
        return;
    }

    // Om kommandot inte börjar med g är det okänt.
    if (*cursor != 'g' && *cursor != 'G') {
        puts("Okänt kommando. Använd g <gain> eller q.");
        return;
    }

    // Läs talet som står efter g.
    cursor = skip_spaces(cursor + 1);
    errno = 0;
    char *end = NULL;
    long factor = strtol(cursor, &end, 10);
    // cursor == end betyder att ingen siffra lästes och ERANGE betyder för stort/litet tal.
    if (cursor == end || errno == ERANGE) {
        puts("Ogiltig gain. Tillåtna värden: 1, 2, 4, 8, 48, 96.");
        return;
    }

    // Kontrollera att inget extra står efter talet och att gain-värdet stöds.
    uint8_t gain_code;
    if (*skip_spaces(end) != '\0' ||
        gain_factor_to_code(factor, &gain_code) != 0) {
        puts("Ogiltig gain. Tillåtna värden: 1, 2, 4, 8, 48, 96.");
        return;
    }

    // Skicka den nya gain-koden till trådarna och skriv ut det faktiska värdet.
    int32_t actual_gain;
    int error_number = workers_set_gain(gain_code, &actual_gain);
    if (error_number == 0) {
        printf("Gain inställd till %" PRId32 "x.\n", actual_gain);
    } else if (error_number != ECANCELED) {
        fprintf(stderr, "Kunde inte ändra gain: %s\n",
                strerror(error_number));
    }
}

// Läser kommandon från tangentbordet tills programmet ska avslutas.
static int read_commands(void)
{
    char line[128];
    size_t length = 0;
    bool too_long = false;
    bool prompt_needed = true;

    while (!workers_stopping()) {
        // Skriv kommandoprompten på nytt efter att ett kommando har lästs.
        if (prompt_needed) {
            fputs("Kommando (g <gain>, q): ", stdout);
            fflush(stdout);
            prompt_needed = false;
        }

        // Vänta högst 250 ms på input så att loopen regelbundet kan kontrollera stoppsignalen.
        struct pollfd input = { .fd = STDIN_FILENO, .events = POLLIN };
        int ready = poll(&input, 1, 250);
        if (ready < 0) {
            // Ett avbrutet anrop görs om igen.
            if (errno == EINTR) {
                continue;
            }
            perror("poll");
            return -1;
        }
        // Ingen input än, fortsätt vänta.
        if (ready == 0) {
            continue;
        }

        char character;
        ssize_t bytes_read = read(STDIN_FILENO, &character, 1);
        if (bytes_read < 0) {
            // Ett avbrutet läsanrop görs om igen.
            if (errno == EINTR) {
                continue;
            }
            perror("read");
            return -1;
        }
        // EOF betyder att stdin har stängts.
        if (bytes_read == 0) {
            break;
        }
        // Vagnretur ignoreras eftersom newline används som radslut.
        if (character == '\r') {
            continue;
        }
        if (character != '\n') {
            if (length < sizeof(line) - 1) {
                line[length++] = character;
            } else {
                // Kommandot är för stort för line-bufferten.
                too_long = true;
            }
            continue;
        }

        // Bara kör kommandot om det fick plats i bufferten.
        if (too_long) {
            puts("\nKommandot är för långt.");
        } else {
            line[length] = '\0';
            handle_command(line);
        }
        length = 0;
        too_long = false;
        prompt_needed = true;
    }

    return 0;
}

int main(void)
{
    // Initiera först trådhanteringens resurser.
    int error_number = workers_init();
    if (error_number != 0) {
        fprintf(stderr, "Kunde inte initiera trådhantering: %s\n",
                strerror(error_number));
        return 1;
    }

    // Initiera sensorn på I2C-adapter 1 (/dev/i2c-1).
    if (init(1) < 0) {
        int init_error = errno != 0 ? errno : EIO;
        fprintf(stderr, "Initiering av LTR-303: %s\n", strerror(init_error));
        workers_destroy();
        return 1;
    }

    puts("Rate Monotonic: producer 80 (100 ms), larm 70 (250 ms), "
         "consumer 60 (2 s), SCHED_FIFO.");
    puts("Ange gain som faktor (1, 2, 4, 8, 48 eller 96). Avsluta med q.");

    // Starta trådarna och läs sedan kommandon från användaren.
    int result = workers_start();
    if (result != 0) {
        fprintf(stderr, "Kunde inte starta SCHED_FIFO-trådarna: %s\n",
                strerror(result));
    } else if (read_commands() != 0) {
        result = EIO;
    }

    // Be alla trådar avsluta och vänta tills de är färdiga.
    workers_request_stop();
    int join_error = workers_join();
    if (join_error != 0) {
        fprintf(stderr, "Kunde inte joina tråd: %s\n", strerror(join_error));
        result = join_error;
    }

    // Stäng av sensorn innan programmet avslutas.
    if (set_inactive() < 0) {
        int inactive_error = errno != 0 ? errno : EIO;
        fprintf(stderr, "Kunde inte sätta sensorn i standby: %s\n",
                strerror(inactive_error));
        result = inactive_error;
    }

    // Visa statistik och sätt felstatus om någon tråd har misslyckats.
    workers_print_statistics();
    if (workers_failed() && result == 0) {
        result = EIO;
    }

    // Frigör trådhanteringens resurser sist.
    error_number = workers_destroy();
    if (error_number != 0) {
        fprintf(stderr, "Kunde inte frigöra trådhantering: %s\n",
                strerror(error_number));
        result = error_number;
    }
    return result == 0 ? 0 : 1;
}
